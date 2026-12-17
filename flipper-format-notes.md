# Flipper Zero format notes

This project loads Flipper Zero's **data** formats, not its compiled apps.

## Why not `.fap` apps

Flipper apps (`.fap`) are compiled ARM Cortex-M4 ELF binaries built against Flipper's FURI RTOS/HAL. The ESP32-S3 is Xtensa LX7 — a completely different instruction set and OS. There's no path to running `.fap` binaries on this hardware. What's portable is the data those apps read and write, which is plain text and open.

## Supported

| Format | Extension | Hardware | Status |
|---|---|---|---|
| Sub-GHz capture (RAW) | `.sub` | CC1101 | Full — timing-array replay, protocol-agnostic |
| Sub-GHz capture (named protocol) | `.sub` | CC1101 | Metadata parsed; per-protocol encoder (Princeton, etc.) not yet implemented |
| Infrared (raw) | `.ir` | IR LED (RMT) | Full — duration-array replay |
| Infrared (parsed/NEC etc.) | `.ir` | IR LED (RMT) | Needs a protocol library (e.g. IRremoteESP8266) wired in for the named-protocol send call |
| NFC (Mifare/ISO14443) | `.nfc` | PN5180 | UID/ATQA/SAK/block data parsed and loadable; full card emulation (crypto1 for locked sectors) not implemented |

## Not supported

- **125kHz RFID** (`.rfid`, EM4100/HID Prox): the PN5180 is 13.56MHz (HF) only. Flipper's LF RFID reading is separate hardware on their board. Would need an add-on like an RDM6300 or a custom LF coil + comparator front end, which isn't in this build's BOM.
- **iButton** (`.ibtn`): not wired on this build (no 1-Wire interface).
- **BadUSB**: Flipper's BadUSB apps are a different mechanism entirely (USB HID emulation via its own app runtime) — out of scope here, though the ESP32-S3's native USB OTG could theoretically support something similar as a separate project.

## Folder layout

Files go on the SD card mirroring Flipper's own `/ext` layout, so dumps copied straight off a real Flipper's SD card work without renaming:

```
/APPS/SubGHz/*.sub
/APPS/IR/*.ir
/APPS/NFC/*.nfc
```
