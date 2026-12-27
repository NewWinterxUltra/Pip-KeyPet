package com.novikov.piplink

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.net.Uri
import android.provider.ContactsContract
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.util.Log
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import androidx.core.content.ContextCompat
import java.util.TimeZone

/** Keeps the BLE link, the call monitor and the music monitor alive in the background. */
class PipService : Service() {
    companion object {
        const val TAG = "PipService"
        const val CHANNEL = "pip_link"
        private const val NOTIF = 7

        @Volatile
        var instance: PipService? = null

        @Volatile
        var state = "не подключено"

        /** phone.h PHONE_PRIV_*: 2 = off (nothing is sent), 1 = hidden, 0 = open. */
        @Volatile
        var privacy = 1
    }

    private var ble: BleClient? = null
    private var calls: CallMonitor? = null
    private var media: MediaMonitor? = null
    private val handler = Handler(Looper.getMainLooper())

    private val ticker = object : Runnable {
        private var n = 0
        override fun run() {
            if (ble?.ready == true) {
                sendLine("PING")
                if (n % 2 == 0) sendTime()
            }
            updateNotification()
            n++
            handler.postDelayed(this, 30000)
        }
    }

    override fun onCreate() {
        super.onCreate()
        instance = this
        createChannel()
        startForegroundNow()
        ble = BleClient(this, ::onLine) { sendTime() }
        ble?.start()
        calls = CallMonitor(this, ::sendLine).also { it.start() }
        media = MediaMonitor(this, ::sendLine).also { it.start() }
        handler.post(ticker)
        Log.i(TAG, "started")
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int = START_STICKY

    override fun onDestroy() {
        handler.removeCallbacksAndMessages(null)
        media?.stop()
        calls?.stop()
        ble?.stop()
        instance = null
        state = "остановлено"
        Log.i(TAG, "stopped")
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun createChannel() {
        val nm = getSystemService(NotificationManager::class.java)
        if (nm.getNotificationChannel(CHANNEL) == null) {
            nm.createNotificationChannel(
                NotificationChannel(CHANNEL, "Связь с Пипом", NotificationManager.IMPORTANCE_LOW).apply {
                    description = "Pip Link держит Bluetooth-связь с брелоком"
                    setShowBadge(false)
                }
            )
        }
    }

    private fun notification(): Notification {
        val open = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
        return NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(android.R.drawable.stat_sys_data_bluetooth)
            .setContentTitle("Pip Link")
            .setContentText(state)
            .setContentIntent(open)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .build()
    }

    private fun startForegroundNow() {
        val type = if (Build.VERSION.SDK_INT >= 29) ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE else 0
        ServiceCompat.startForeground(this, NOTIF, notification(), type)
    }

    private fun updateNotification() {
        try {
            getSystemService(NotificationManager::class.java).notify(NOTIF, notification())
        } catch (_: Exception) {
        }
    }

    private fun sendLine(line: String) {
        ble?.write(line)
    }

    private fun sendTime() {
        val tz = TimeZone.getDefault().getOffset(System.currentTimeMillis()) / 60000
        sendLine("TIME ${System.currentTimeMillis() / 1000} $tz")
    }

    fun note(uid: Int, app: String, title: String, text: String, hh: Int, mm: Int) {
        if (privacy == 2) return
        sendLine("NOTE $uid|${Protocol.clean(app, 23)}|${Protocol.clean(title, 47)}|${Protocol.clean(text, 460)}|$hh|$mm|0")
    }

    fun gone(uid: Int) {
        if (privacy == 2) return
        sendLine("NOTE_GONE $uid")
    }

    private fun onLine(line: String) {
        Log.d(TAG, "<- $line")
        when {
            line.startsWith("CMD ") -> command(line.substring(4))
            line.startsWith("PRIVACY ") -> privacy = line.substring(8).trim().toIntOrNull() ?: privacy
            line.startsWith("STATE ") -> Log.i(TAG, "Pip: $line")
            line == "PONG" -> {}
            else -> {}
        }
    }

    /** Send five phone-number entries only when Pip explicitly requests a page. */
    fun sendContactsPage(requestedOffset: Int) {
        if (!bleReady()) return
        if (ContextCompat.checkSelfPermission(this, android.Manifest.permission.READ_CONTACTS) != PackageManager.PERMISSION_GRANTED) {
            val request = PendingIntent.getActivity(
                this, 81,
                Intent(this, MainActivity::class.java).putExtra("request_contacts", true)
                    .putExtra("contacts_offset", requestedOffset.coerceAtLeast(0)),
                PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
            )
            val prompt = NotificationCompat.Builder(this, CHANNEL)
                .setSmallIcon(android.R.drawable.stat_sys_data_bluetooth)
                .setContentTitle("Pip Link: разрешить контакты")
                .setContentText("Нажми, чтобы разрешить доступ и показать контакты на Пипе.")
                .setContentIntent(request)
                .setAutoCancel(true)
                .build()
            getSystemService(NotificationManager::class.java).notify(81, prompt)
            sendLine("CONTACTS_ERROR|permission_required")
            return
        }

        val offset = requestedOffset.coerceAtLeast(0)
        val uri = ContactsContract.CommonDataKinds.Phone.CONTENT_URI
        val projection = arrayOf(
            ContactsContract.CommonDataKinds.Phone.DISPLAY_NAME,
            ContactsContract.CommonDataKinds.Phone.NUMBER
        )
        val selection = "${ContactsContract.CommonDataKinds.Phone.NUMBER} IS NOT NULL AND TRIM(${ContactsContract.CommonDataKinds.Phone.NUMBER}) != ''"
        val sortOrder = "${ContactsContract.CommonDataKinds.Phone.DISPLAY_NAME} COLLATE LOCALIZED ASC"
        try {
            contentResolver.query(uri, projection, selection, null, sortOrder)?.use { cursor ->
                val nameCol = cursor.getColumnIndex(ContactsContract.CommonDataKinds.Phone.DISPLAY_NAME)
                val numberCol = cursor.getColumnIndex(ContactsContract.CommonDataKinds.Phone.NUMBER)
                val total = cursor.count
                var delayMs = 0L
                sendContactsLine("CONTACTS_BEGIN|$total|$offset", delayMs)
                delayMs += 90
                val end = minOf(offset + 5, total)
                for (index in offset until end) {
                    if (!cursor.moveToPosition(index)) continue
                    val name = Protocol.clean(cursor.getString(nameCol), 52)
                    val number = Protocol.clean(cursor.getString(numberCol), 32)
                    if (number.isNotBlank()) {
                        sendContactsLine("CONTACT|$index|$name|$number", delayMs)
                        delayMs += 90
                    }
                }
                sendContactsLine("CONTACTS_END", delayMs)
            } ?: sendLine("CONTACTS_ERROR|unavailable")
        } catch (_: SecurityException) {
            sendLine("CONTACTS_ERROR|permission_required")
        } catch (_: Exception) {
            sendLine("CONTACTS_ERROR|unavailable")
        }
    }

    private fun sendContactsLine(line: String, delayMs: Long) {
        handler.postDelayed({ if (bleReady()) sendLine(line) }, delayMs)
    }

    private fun bleReady(): Boolean = ble?.ready == true

    private fun openDialer(index: Int) {
        if (index < 0 || ContextCompat.checkSelfPermission(this, android.Manifest.permission.READ_CONTACTS) != PackageManager.PERMISSION_GRANTED) return
        try {
            contentResolver.query(
                ContactsContract.CommonDataKinds.Phone.CONTENT_URI,
                arrayOf(ContactsContract.CommonDataKinds.Phone.NUMBER),
                "${ContactsContract.CommonDataKinds.Phone.NUMBER} IS NOT NULL AND TRIM(${ContactsContract.CommonDataKinds.Phone.NUMBER}) != ''",
                null,
                "${ContactsContract.CommonDataKinds.Phone.DISPLAY_NAME} COLLATE LOCALIZED ASC"
            )?.use { cursor ->
                if (!cursor.moveToPosition(index)) return
                val number = cursor.getString(0)?.trim().orEmpty()
                if (number.isBlank() || number.length > 40) return
                startActivity(Intent(Intent.ACTION_DIAL, Uri.fromParts("tel", number, null)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
            }
        } catch (_: Exception) {
            sendLine("DIAL_ERROR|unavailable")
        }
    }

    private fun command(text: String) {
        val p = text.trim().split(Regex("\\s+"))
        if (p.isEmpty()) return
        when (p[0]) {
            "DISMISS" -> p.getOrNull(1)?.toIntOrNull()?.let { PipNotificationListener.cancel(it) }
            "ANSWER" -> calls?.answer()
            "DECLINE" -> calls?.decline()
            "PLAY_PAUSE" -> media?.command("play_pause")
            "NEXT" -> media?.command("next")
            "PREV" -> media?.command("prev")
            "VOL_UP" -> media?.command("vol_up")
            "VOL_DOWN" -> media?.command("vol_down")
            "SHUTTER" -> Log.i(TAG, "camera shutter is HID-only on Android")
            "CONTACTS" -> sendContactsPage(p.getOrNull(1)?.toIntOrNull() ?: 0)
            "DIAL" -> p.getOrNull(1)?.toIntOrNull()?.let { openDialer(it) }
        }
    }
}
