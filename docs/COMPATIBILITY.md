# Compatibility

[Documentation home](../README.md) · [Hardware](HARDWARE.md) · [Installation](INSTALLATION.md) · [Documentation index](../README.md#documentation)

[Cardputer models](#cardputer-models) · [Storage and connections](#storage-and-connections)

## Cardputer models

| Model | Status |
| --- | --- |
| **M5Stack Cardputer K132** | The project owner confirmed sound output and audio playback on the previous build. The project owner has also accepted the rc-0.1.0.a image on K132. Requires an existing bmorcelli Launcher installation and a suitable application slot. |
| **M5Stack Cardputer-Adv K132-Adv** | Firmware target. Separate device acceptance and analog audio checks are pending. |
| **M5Stack Cardputer V1.1** | Shares an SDK board identity with the original Cardputer. Separate device acceptance is pending. |
| Other Cardputer variants and generic ESP32-S3 boards | Outside the documented target set. |

## Storage and connections

| Configuration | Requirements and verification |
| --- | --- |
| FAT32 microSD | Required to keep files and settings. Check mount and write status in the app. |
| USB file transfer | Directory and full-card modes are available. Physical ejection and remount have yet to be verified for this build. |
| Wired headphones using a USB DAC | The original Cardputer K132 supports USB audio output through a compatible active DAC with UAC 1.0 playback at 48 kHz, stereo, 16-bit PCM. Accessory compatibility depends on the adapter and its power requirements. [Headphone setup](CONNECTIVITY.md#wired-headphones-on-cardputer-k132). |
| Bluetooth time | Requires a peer that initiates BLE connection and exposes Current Time Service. Compatibility depends on the phone and its software. |

The K132 result is based on the owner's on-device acceptance. Host checks also cover the app image size and checksum, menu rendering, metronome logic, settings persistence, and application routing.
