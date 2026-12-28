# Pixel Watch-inspired Pip experience

This is an implementation target for Pip-KeyPet, not a claim that the features are already complete.

## Product direction

Use Google Pixel Watch / Wear OS as the interaction and visual reference, adapted to the 466x466 round AMOLED and the existing ESP32-S3 firmware. Preserve every classic Pipa app, game, Pip personality behavior, BLE feature and hardware control. New surfaces are additive.

The first theme groundwork is in `ui/theme.c`: the former experimental MD3 slot is now labelled **Pixel Watch** and uses an OLED-black base, graphite surfaces, cool blue focus colour, mint status colour, rounded geometry and outline icons. This is only the shared palette; the app screens and navigation still need a full migration.

## Navigation target

- Watch face: time/date, Pip, battery and configurable glanceable complications.
- Horizontal swipes: a configurable tile carousel.
- Swipe down: quick settings.
- Swipe up: notification stream.
- App launcher: all classic Pipa apps plus new apps; games remain grouped.
- Long-press watch face: face and complication customization.
- Hardware buttons retain reliable back/home behavior.

## Features to implement

| Feature | Data / implementation path | Acceptance criteria |
|---|---|---|
| Watch faces | Native LVGL layouts, theme palette, clock/date and configurable complications | Several distinct faces; user can switch and configure visible complications |
| Tiles | LVGL tile carousel driven by existing app IDs and compact tile renderers | Weather, activity, media, calendar, Pip status and battery reachable by swipe; order configurable |
| Quick settings | Local display settings plus BLE connection state | Brightness, sound/vibration where hardware supports it, screen lock, connection status and shortcuts |
| Notifications | Existing Android NotificationListener + BLE NOTE protocol | Scroll, open, dismiss; privacy modes remain enforced |
| Weather | Android companion fetches forecast and sends compact BLE updates; manual city first, optional phone location only after permission | Current conditions, hourly and multi-day forecast, stale/offline/error states |
| Music | Existing Android MediaSession monitor and BLE track/control protocol | Artwork where practical, title/artist, playback state, seek/progress if protocol permits, previous/play/next/volume |
| Contacts and calls | Existing ContactsContract and CallMonitor integration | Search, paging, multiple numbers per contact, dialer launch, incoming-call state and permission errors |
| Activity | Existing board accelerometer/IMU step estimate; optional Android step-counter data with explicit permission | Daily step estimate and movement summary; clearly identify source and reset period |
| Calendar | Android Calendar Provider through companion app with explicit permission | Upcoming events, time/location summary and empty/permission/offline states |
| Timers and alarms | Existing timer/stopwatch apps; Android alarm handoff where reliable | Consistent controls, persistent timer state and clear completion feedback |
| Camera remote | Companion camera intent / CameraX workflow where supported | Remote shutter only when phone app is active and permission granted |
| Voice notes | Existing microphone path plus local storage or phone transfer | Record, playback/transfer, clear storage limits and permission/error handling |
| Pip status | Existing pet state and behavior engine | Food, energy, mood and care state available as glanceable complication/tile |

## Sensor and data-source rules

- The board has an accelerometer/IMU path. The current `ui/imu.c` estimates steps from motion and detects orientation, shaking and free-fall-like events. Treat step counts as estimates, not medical-grade activity data.
- Do not invent heart rate, blood oxygen, ECG, skin temperature, sleep stages or GPS readings. The board does not expose the corresponding sensors in the inspected firmware.
- If Android provides a supported sensor/data API, request the minimum permission at the moment the user enables that feature, explain the source, and show unavailable/stale states honestly.
- Weather can use internet/location data from the phone; location must be optional, with manual city selection as a fallback.
- Features requiring an online service must have loading, offline, timeout and stale-data behavior.

## Engineering sequence

1. Complete the Pixel Watch visual system and navigation surfaces without deleting classic Pipa functionality.
2. Build the tile/complication data model and settings persistence.
3. Implement weather end-to-end through Android companion and BLE protocol.
4. Harden contacts, notifications and media sessions.
5. Add calendar, activity summaries, camera remote and voice-note workflows where the phone/board APIs support them.
6. Run simulator, companion protocol tests, Android build and ESP-IDF firmware build for each integration; then perform physical-device testing.

## Definition of done

A feature is not done because it compiles. It must have a usable screen, real data path, permission/error/offline states, protocol tests where applicable, simulator coverage, successful Android/firmware builds, and physical-device verification when hardware behavior is involved.
