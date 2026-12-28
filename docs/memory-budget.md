# Pip memory budget and monitoring

## Board configuration (from this repository)

The configured Waveshare ESP32-S3-Touch-AMOLED-1.75C target is ESP32-S3R8 with:
- 32 MiB SPI flash (`CONFIG_ESPTOOLPY_FLASHSIZE_32MB`).
- 8 MiB octal PSRAM (`CONFIG_SPIRAM`, `CONFIG_SPIRAM_MODE_OCT`).
- Two 4 MiB OTA application slots (`ota_0` and `ota_1`).
- A separate SPIFFS storage partition for assets/data.

These are configured hardware/project values, not a live reading from a physical device.

## What must be monitored

1. **Firmware image / app partition:** the linked application must fit in each 4 MiB OTA slot. The ESP-IDF partition-size check is a hard build gate.
2. **Internal SRAM:** critical for DMA buffers, task stacks, interrupts and other allocations with internal-memory capabilities. Free total alone is insufficient; monitor the largest free block and minimum-ever free heap too.
3. **PSRAM:** used for the 466x466 RGB565 display framebuffer and large allocations. Monitor free total, largest free block and minimum-ever free heap.
4. **Task stacks:** inspect high-water marks for UI/render, panel, BLE and audio tasks after representative workloads.
5. **Flash storage:** keep the partition table's OTA and storage layout in view; a large free flash number does not increase the 4 MiB app-slot limit.

## Existing runtime telemetry

The board firmware already reports free PSRAM and free internal heap every five seconds in the sensor/status log. The developer HUD also shows internal free heap and free PSRAM. This is useful live telemetry, but it does not yet report largest allocatable blocks or minimum-ever free heap.

## Build telemetry

`tools/release.sh` now runs:
- `idf.py size`
- `idf.py size-components`

after the release build. These reports are emitted in CI so image growth and large components can be tracked over time. Keep a comfortable margin below the 4 MiB app partition; do not treat a barely fitting image as safe.

## Feature budgeting rules

- Prefer vector/native LVGL elements and reuse fonts/icons; avoid shipping duplicate full-size assets.
- Decode or load large artwork on demand, and release buffers when leaving an app.
- Put large non-DMA buffers in PSRAM; keep DMA and latency-critical allocations in internal RAM.
- Bound caches, image sizes, notification history and forecast/calendar payloads.
- Avoid unbounded dynamic allocation and fragmentation; reuse buffers for recurring BLE/UI updates.
- Before adding a feature, record its flash increase and its peak internal/PSRAM heap cost.
- Test memory while BLE is connected and while switching through heavy screens, not only at idle.

## Definition of memory-safe

A feature is not accepted solely because the firmware links. The release must fit the OTA partition with headroom, and runtime tests must show adequate internal and PSRAM largest-block sizes, heap minima and task-stack margins during worst-case UI, BLE and audio use.
