# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Build/Flash/Monitor

This is an ESP-IDF v6.0.1 project targeting ESP32-S3. All commands use `idf.py` from the project root. The ESP-IDF setup is at `~/.espressif/v6.0.1/esp-idf`.

```bash
source ~/.espressif/v6.0.1/esp-idf/export.sh  # once per shell session
idf.py set-target esp32s3                      # already set
idf.py build                                   # full build
idf.py -p /dev/ttyUSB0 flash                   # build + flash
idf.py -p /dev/ttyUSB0 flash monitor           # build + flash + serial monitor
idf.py -p /dev/ttyUSB0 monitor                 # serial monitor only
idf.py fullclean                               # wipe build artifacts
```

Display config (GPIO, dimensions, inversion) is in Kconfig (`components/st7789/Kconfig.projbuild`) and `sdkconfig`. Use `idf.py menuconfig` to change.

## Project: Smart Home Display

This ESP32-S3 acts as a **display panel** simulating four smart home devices (AC, fan, drying rack, window). Another ESP32 (Transmitter) sends control commands over TCP/WiFi.

### Architecture

```
Transmitter ESP32                      Display ESP32 (this project)
(TCP Client)                           (TCP Server :3333)
     │                                        │
     │  ─── TCP connect ──────────────────→  │
     │  ─── send 1 byte ──────────────────→  │  → update screen
     │  ─── disconnect ───────────────────→  │  → keep state, re-accept
```

**Communication protocol** is documented in [PROTOCOL.md](PROTOCOL.md). Data format: 1 byte, bit 0=AC, bit 1=Fan, bit 2=Rack, bit 3=Window (1=ON, 0=OFF).

### Source layout

- `main/main.c` — The entire application (~420 lines). Contains:
  - WiFi STA connection (SSID/password at line 25-26)
  - TCP server task (non-blocking accept, port 3333)
  - 4-panel display: Chinese labels (24x24 pixel bitmaps) + ON/OFF status + geometric icons
  - ST7789 display driver usage
  - SPIFFS font loading (ILGH16XB.FNT, 8x16 ASCII)
- `components/st7789/` — ST7789 TFT LCD driver over SPI. Handles all drawing primitives and fontx text rendering.
- `font/` — Contains only `ILGH16XB.FNT` (8x16 Gothic ASCII font). The directory is compiled into a SPIFFS partition and flashed automatically.

### Key design details

- **TCP server**: `listen_sock` is non-blocking (`O_NONBLOCK`). Every 100ms the loop calls `accept()` (non-blocking) then `recv()` (1s timeout). When Transmitter reconnects after reset, the new connection is picked up within one loop iteration — no stuck-in-dead-socket problem.
- **Chinese characters**: 9 characters (空调风扇晾衣架窗户) stored as 24x24 pixel bitmaps (72 bytes each), rendered pixel-by-pixel via `lcdDrawPixel()`. Generated from AR PL UKai CN font using Python PIL.
- **WiFi**: Station mode, connects on boot. TCP server starts after WiFi is up (30s timeout).
- **NVS**: Initialized in `app_main()` for WiFi PHY calibration data.
- **Task stack**: smart_home_task 8KB, tcp_server_task 4KB.

### Dependencies

No external managed components. All dependencies are part of ESP-IDF:
- SPI driver, FreeRTOS, SPIFFS, WiFi, lwIP, NVS

### Removed from original project

The original project was a graphics demo (ST7789 test patterns, JPEG/PNG decoding, BMP, multi-font rendering). All of that has been removed:
- JPEG decoder (`decode_jpeg*.c/h`, `esp_jpeg` component)
- PNG decoder (`pngle.c/h`, `decode_png.c/h`)
- BMP support (`bmpfile.h`)
- All demo images (JPEG, PNG, BMP)
- All fonts except `ILGH16XB.FNT`
- BLE/NimBLE (replaced by WiFi/TCP)
