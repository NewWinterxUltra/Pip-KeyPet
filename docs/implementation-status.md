# Pip-KeyPet implementation status and acceptance gates

This file is the engineering checklist for the Pixel Watch-inspired Pip rebuild. It deliberately separates code that exists from features that are integrated and tested on hardware.

## Verified in the current development branch

| Area | Existing implementation | Still required before acceptance |
|---|---|---|
| Android companion | BLE client/service, on-demand contacts, call monitor, MediaSession music monitor, notification listener, clock sync | Build/install APK; test permission denial/revocation, reconnects, background restrictions, multiple phone vendors |
| Contacts | Android READ_CONTACTS permission flow, paged phone-number list, Android system dialer handoff | Test empty/multiple-number contacts, long lists, disconnect during paging, privacy and permission changes |
| Music | Android MediaSession metadata and transport controls | Test popular players, absent artwork behavior, playback state changes, reconnect and command failures |
| Notifications | Android NotificationListenerService forwards title/text and removals | Test grouped/ongoing notifications, privacy modes, large text, permission revocation |
| Display theme | A selectable Pixel Watch-inspired palette exists in ui/theme.c | This is not a complete Pixel Watch redesign: migrate each screen, typography, shapes, motion, watch face, app launcher and navigation; verify on the 466x466 panel |
| Browser flasher | docs/index.html uses esptool-js and docs/firmware/firmware.js | Verify generated image matches partition map and test full USB flash/reboot on the actual board |
| Simulator | Headless simulator and image/behavior checks exist | Keep tests passing after every UI and firmware change; retain failing frames as CI artifacts |

## Features not yet implemented in the inspected branch

- Weather: no end-to-end city setting, geocoding, forecast fetch, BLE payload, persistent cache or watch screen was found.
- Wi-Fi: no Wi-Fi provisioning, saved network credentials, connection manager, status UI or tested network feature was found.
- Pixel Watch interaction model: no complete swipe-based tile carousel, notification shade and quick-settings experience was found.
- Calendar: no calendar data provider and watch-side calendar screen were found.
- Activity: the IMU/simulator can estimate movement and steps, but there is no verified end-to-end activity dashboard and phone data integration.

## Required architecture

### Weather
1. Configure a city in the browser panel; validate and persist the city name on the device.
2. Pip Link resolves the city with geocoding and requests current, hourly and daily forecast data from Open-Meteo.
3. Send bounded, versioned weather messages over the existing companion BLE channel.
4. Firmware validates every field, stores the last valid snapshot in NVS, and renders current conditions and forecast.
5. Show source, update time, stale/offline state and explicit error states. Never display fabricated values.

### Wi-Fi
1. Add an explicit provisioning flow in the browser panel using USB serial; never expose credentials in logs or QR links.
2. Store credentials in NVS with a reset/forget-network action.
3. Use ESP-IDF Wi-Fi station mode with bounded reconnect/backoff and a clear disconnected/connecting/connected/error state.
4. Keep BLE and core pet behavior available when Wi-Fi is absent.
5. Do not add cloud dependencies until a concrete feature needs them; weather remains phone-mediated unless a measured benefit justifies device Wi-Fi.

### Pixel Watch-inspired interface
- Build a coherent design system, not a recolored legacy theme.
- Provide a watch face, horizontally navigable tiles, vertically accessible notifications and quick settings, and a searchable/scrollable app launcher.
- Preserve every classic Pipa app and its state.
- Respect the circular 466x466 display, touch targets, OLED power use and memory budget.

## Release acceptance gates

A feature is complete only when all applicable gates pass:
- Unit/source checks and simulator behavior/image checks.
- Android debug APK builds and installs.
- ESP-IDF firmware builds and partition/size reports remain within budget.
- BLE protocol compatibility checks pass for firmware and Android companion.
- Browser panel can configure and operate the feature.
- Physical-board test covers cold boot, reconnect, sleep/wake, low battery and recovery from unavailable phone/network.
- Release artifacts are attached and their checksums/version match the tested source commit.

A successful compile alone is not a release approval. Until the physical-board gates are recorded, the firmware must be described as a test build, not as ready for normal use.
