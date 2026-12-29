#!/usr/bin/env python3
"""Checks that the firmware, both companion apps and the docs agree on Pip Link.

Run: python tools/check_companion.py
No Bluetooth or board needed: it reads the sources and the built artifacts.
"""
import json
import os
import re
import sys

SOURCE_ONLY = "--source-only" in sys.argv

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ok = True


def check(name, cond, detail=""):
    global ok
    print(("ok    " if cond else "FAIL  ") + name + ("" if cond else "  " + str(detail)))
    ok &= bool(cond)


def read(path):
    return open(os.path.join(ROOT, path), encoding="utf-8", errors="replace").read()


def uuids(text, pattern):
    return [m.group(1).lower() for m in re.finditer(pattern, text, re.I)]


ble = read("firmware/main/ble.c")
android = "\n".join(
    read(os.path.join("apps/android/app/src/main/java/com/novikov/piplink", f))
    for f in sorted(os.listdir(os.path.join(ROOT, "apps/android/app/src/main/java/com/novikov/piplink")))
    if f.endswith(".kt")
)
windows = read("apps/windows/pip_link.py")
doc = read("docs/companion.md")

fw = uuids(ble, r'uuid\(&COMP(?:_RX|_TX|_INFO)?,\s*"([0-9a-f-]{36})"')
an = uuids(android, r'UUID\.fromString\("([0-9a-f-]{36})"')
docuu = uuids(doc, r"`(50495044-[0-9a-f-]{27})`")
check("firmware defines 4 Pip Link UUIDs", len(fw) == 4, fw)
check("Android has the same service/RX/TX", an[:3] == fw[:3], (an[:3], fw[:3]))
check("docs list the same 4 UUIDs", docuu[:4] == fw, (docuu[:4], fw))
check("Windows has the same service/RX/TX", all(u in windows.lower() for u in fw[:3]), fw[:3])

check("firmware serves the INFO string", "Pip companion 1" in ble)
for word in ("HELLO", "TIME", "NOTE", "CALL", "TRACK", "PRIVACY"):
    check(f"firmware understands {word}", word in ble)
for word in ("HELLO", "TIME", "NOTE", "TRACK"):
    check(f"both apps send {word}", word in android and word in windows, (word,))
check("Android sends CALL (calls are Android-only)", "CALL " in android)
check("Android supports on-demand contacts", '"CONTACTS" -> sendContactsPage' in android and "READ_CONTACTS" in android)
check("contact paging and dialing use the same filtered phone rows", android.count("TRIM(${ContactsContract.CommonDataKinds.Phone.NUMBER}) != ''") == 2)
check("Android opens the system dialer, not a direct call", "Intent.ACTION_DIAL" in android and "Intent.ACTION_CALL" not in android)
check("contacts protocol is documented", "CONTACTS_BEGIN" in doc and "CMD CONTACTS" in doc and "CMD DIAL" in doc)
check("Windows says calls are unavailable", "calls are not available on Windows" in windows)
check("Pixel Watch theme is selectable", '.name = "Pixel Watch"' in read("ui/theme.c") and '[TH_MATERIAL]' in read("ui/theme.c") and 'if (!themes[i].hidden)' in read("ui/apps.c"))
clock = read("ui/apps.c")
check("Pixel Watch clock uses Material semantic colors", "bool material = th == &themes[TH_MATERIAL]" in clock and "material ? th->accent" in clock and "material ? th->good" in clock)

weather = read("firmware/main/weather.c")
ui = read("ui/apps.c")
panel = read("docs/index.html")
debug = read("firmware/main/debug.c")
check("weather geocoding and forecast use HTTPS", "https://geocoding-api.open-meteo.com" in weather and "https://api.open-meteo.com" in weather)
check("weather HTTPS uses the ESP certificate bundle", "esp_crt_bundle_attach" in weather and "CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y" in read("firmware/sdkconfig.defaults"))
check("Wi-Fi settings are accepted only after NVS commit", "if (!save_config(next_city, next_ssid, next_password))" in weather and "nvs_commit(h)" in weather)
check("Wi-Fi reconnect is attempted after disconnect", "WIFI_EVENT_STA_DISCONNECTED" in weather and "esp_wifi_connect();" in weather)
check("first-time weather setup starts Wi-Fi without reboot", "weather_start();" in weather[weather.index("configured = true;"):weather.index("return true;", weather.index("configured = true;"))])
check("weather refresh resumes promptly after Wi-Fi reconnect", "for (int i=0; i<1800 && connected; i++)" in weather and "vTaskDelay(pdMS_TO_TICKS(1000))" in weather)
check("weather readings are copied safely between task and UI", "taskENTER_CRITICAL(&weather_mux)" in weather and "taskEXIT_CRITICAL(&weather_mux)" in weather)
check("configured city remains visible before the first forecast", 'memcpy(current.city, loaded_city, sizeof current.city)' in weather and 'configured ? data.city : "Погода"' in ui)
check("debug interface accepts city and Wi-Fi credentials", '"weather|"' in debug and "weather_configure(p, a, b)" in debug)
check("flash panel waits for device acknowledgement", "weatherAck" in panel and "Сначала подключи Пипа" in panel)
firmware_cmake = read("firmware/main/CMakeLists.txt")
check("firmware declares esp_timer dependency for BLE", "esp_timer" in firmware_cmake.split("REQUIRES", 1)[1])
check("Pip has a live on-device weather screen", "static void weather_open" in ui and "weather_get(&data)" in ui and "lv_timer_create(weather_refresh, 5000" in ui)
check("weather UI is firmware-only and simulator-safe", "#ifdef KEYPET_FIRMWARE" in ui and "KEYPET_FIRMWARE=1" in firmware_cmake)
check("weather screen translates Open-Meteo condition codes", "weather_condition(int code)" in ui and "гроза" in ui and "снег" in ui)
check("weather menu has its own sun-and-cloud icon", "ICON_WEATHER" in read("ui/doodle.h") and "case ICON_WEATHER:" in read("ui/doodle.c") and ".icon = ICON_WEATHER" in ui)
check("weather screen uses the large watch-face numeral font", "wu.temp = th_text(scr, th->digits" in ui and "wu.sun" in ui and "wu.cloud" in ui)
check("weather fetch uses a stable city snapshot", "memcpy(name, city, sizeof name)" in weather and "url_city(name, encoded" in weather)
check("weather drops responses for superseded settings", "config_generation++" in weather and "generation == config_generation" in weather)
check("weather settings are persisted before publishing to the task", weather.index("save_config(next_city, next_ssid, next_password)") < weather.index("memcpy(city, next_city, sizeof city)"))
check("Wi-Fi reconfiguration rolls NVS back if the driver rejects settings", "save_config(old_city, old_ssid, old_password)" in weather and weather.index("esp_wifi_set_config") < weather.index("memcpy(city, next_city, sizeof city)"))
check("Wi-Fi reconnect has one owner for the disconnect path", "err = esp_wifi_disconnect();" in weather and weather.index("esp_wifi_disconnect();") < weather.index("esp_wifi_connect();", weather.index("err = esp_wifi_disconnect();")))
check("weather API failures retry in one minute", "int wait_seconds = updated ? 1800 : 60" in weather and "retrying in one minute" in weather)

ver = re.search(r'PROJECT_VER "([^"]+)"', read("firmware/CMakeLists.txt")).group(1)
bundle = read("docs/firmware/firmware.js")
m = re.search(r"window\.PIP_FIRMWARE = (\{.*\});", bundle, re.S)
check("docs/firmware/firmware.js is a JSON bundle", m is not None)
if m:
    data = json.loads(m.group(1))
    check("panel firmware version matches PROJECT_VER", data.get("version") == ver, (data.get("version"), ver))
    check("panel firmware has all parts", len(data.get("parts", [])) >= 4, len(data.get("parts", [])))

if not SOURCE_ONLY:
    for path, minimum in (
        ("firmware/build/keypet.bin", 1_000_000),
        ("apps/android/PipLink.apk", 1_000_000),
        ("apps/windows/dist/PipLink/PipLink.exe", 1_000_000),
    ):
        p = os.path.join(ROOT, path)
        check(f"artifact {path}", os.path.exists(p) and os.path.getsize(p) >= minimum,
              os.path.getsize(p) if os.path.exists(p) else "missing")

print("ok" if ok else "FAILED")
sys.exit(0 if ok else 1)
