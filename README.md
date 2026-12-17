# ESP-NS12

A custom ESP32-S3 handheld RF/NFC toolkit — ESP32-DIV-inspired, built from scratch with its own wiring, display, and an SD-card loader that reads Flipper Zero's open data formats (Sub-GHz, IR, NFC).

## Hardware

- ESP32-S3-N16R8 (16MB flash, 8MB octal PSRAM)
- ST7789V3 240×280 display
- CC1101 (Sub-GHz, 315/433/868/915MHz)
- 2× E01-2G4M27D (NRF24L01+PA+LNA, 2.4GHz)
- PN5180 (13.56MHz NFC/RFID)
- SD card reader
- IR receiver + IR LED transmitter
- 3 buttons (up / down / select)
- Buck converter (5V → 3.3V)

See [`hardware/wiring-map.html`](hardware/wiring-map.html) for the full block diagram and pin reference.

## Power

- Buck converter output feeds the ESP32-S3's **3.3V pin directly**, bypassing the board's onboard LDO. The onboard 3.3V regulator is unused — the board's 3.3V pin is simply the injection point for the buck's output.
- PN5180 is powered from the raw **5V rail**, not 3.3V — its antenna driver gets meaningfully better NFC read range at 5V. Its "+3V4" pin is the *output* of its own onboard LDO (used internally for logic), not a second supply input — leave it unconnected.
- Don't have USB 5V connected at the same time as the buck feeding the 3.3V pin unless your board's regulator has back-feed protection.

## Pin map

| Function | Pin | Bus |
|---|---|---|
| Display SCK | 12 | SPI1 (dedicated) |
| Display MOSI | 11 | SPI1 |
| Display CS | 10 | SPI1 |
| Display DC | 9 | — |
| Display RST | 8 | — |
| Display backlight | 14 | PWM |
| Shared SCK | 4 | SPI2 |
| Shared MOSI | 5 | SPI2 |
| Shared MISO | 6 | SPI2 |
| CC1101 CS | 7 | SPI2 |
| CC1101 GDO0 | 42 | — |
| NRF24 #1 CS | 15 | SPI2 |
| NRF24 #1 CE | 38 | — |
| NRF24 #1 IRQ | 40 | optional |
| NRF24 #2 CS | 16 | SPI2 |
| NRF24 #2 CE | 39 | — |
| NRF24 #2 IRQ | 41 | optional |
| PN5180 NSS | 17 | SPI2 |
| PN5180 BUSY | 1 | — |
| PN5180 RST | 3 | — |
| SD card CS | 18 | SPI2 |
| IR receiver | 13 | RMT RX |
| IR transmitter | 21 | RMT TX |
| Button: Up | 47 | internal pull-up |
| Button: Down | 48 | internal pull-up |
| Button: Select | 2 | internal pull-up |

Avoided: GPIO0 (boot strap), GPIO19/20 (native USB D-/D+), GPIO26–37 (octal PSRAM on N16R8), GPIO45/46 (strapping).

## Capacitors

| Value | Placement | Purpose |
|---|---|---|
| 470µF electrolytic | buck 3.3V output | bulk smoothing |
| 220µF electrolytic | PN5180 5V VIN | smooths RF-field current pulses |
| 10µF electrolytic/tantalum | each E01-2G4M27D VCC | covers TX current spikes |
| 100nF ceramic | VCC pin of every module | high-frequency decoupling, placed at the pin |

## Firmware

[`firmware/app_loader.ino`](firmware/app_loader.ino) — loads Flipper Zero's `.sub` / `.ir` / `.nfc` data formats off an SD card `/APPS` folder and replays them through the CC1101, IR, and PN5180 hardware. See [`docs/flipper-format-notes.md`](docs/flipper-format-notes.md) for what's supported and what isn't (notably: no Flipper `.fap` app binaries — different CPU architecture — and no 125kHz RFID, which needs separate LF hardware this build doesn't have).

## Status

Early build — hardware wiring finalized, firmware in progress.
