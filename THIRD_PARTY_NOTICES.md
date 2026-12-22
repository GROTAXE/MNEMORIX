# Third-party notices

[Documentation home](README.md) · [Licensing](docs/LICENSING.md) · [Documentation index](README.md#documentation)

This inventory covers identified dependencies in the Launcher Edition build and tools used with it. The included texts apply to their respective components. Distributors of the linked image must also account for the component-specific terms of the exact SDK, library, and runtime objects in that image.

| Component | Version or provenance | Terms and use |
| --- | --- | --- |
| [M5Cardputer](https://github.com/m5stack/M5Cardputer) | 1.1.1 | M5Stack board and keyboard files carry MIT notices naming M5Stack Technology CO LTD. Keep the notices from the exact source snapshot. |
| [Adafruit TCA8418](https://github.com/adafruit/Adafruit_TCA8418) | Adaptation bundled in M5Cardputer 1.1.1 | Keyboard expander driver by Limor Fried for Adafruit Industries. [Upstream BSD license](licenses/third-party/Adafruit-TCA8418-BSD.txt). |
| [M5Unified](https://github.com/m5stack/M5Unified) | 0.2.13 | Board and audio library, [MIT](licenses/third-party/M5Unified-MIT.txt). |
| [M5GFX](https://github.com/m5stack/M5GFX) | 0.2.19 | Display library. [Base MIT license](licenses/third-party/M5GFX-MIT.txt). Embedded components have their own notices. |
| Adafruit GLCD font | Font0 bundled in M5GFX 0.2.19 | Bitmap font used in the firmware display and documentation previews. [BSD notice from the bundled header](licenses/third-party/Adafruit-GLCD-Font-BSD.txt). |
| [QRCode](https://github.com/ricmoo/QRCode) | LGFX adaptation of Richard Moore's implementation | Firmware QR rendering, [MIT notice](licenses/third-party/QR-Code-MIT.txt). |
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson) | 7.4.3 | JSON configuration and web responses, [MIT](licenses/third-party/ArduinoJson-MIT.txt). |
| [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) | 2.6.0 | Bluetooth host, [Apache-2.0](licenses/third-party/NimBLE-Arduino-Apache-2.0.txt) and [notice](licenses/third-party/NimBLE-Arduino-NOTICE.txt). Includes [Apache Mynewt NimBLE](licenses/third-party/Apache-Mynewt-NimBLE-NOTICE.txt) and separately licensed code including [TinyCrypt](licenses/third-party/TinyCrypt-BSD.txt). |
| [minimp3](https://github.com/lieff/minimp3/tree/eeac2cfdd459f29581132419f870c55cb76c1ddc) | `eeac2cfd` | Vendored MP3 decoder, [CC0-1.0](licenses/third-party/minimp3-CC0-1.0.txt). |
| [Espressif USB Host UAC](https://components.espressif.com/components/espressif/usb_host_uac) | Vendored 1.2.0 | Adapted class driver, [Apache-2.0](licenses/third-party/USB-Host-UAC-Apache-2.0.txt). It carries Espressif Systems (Shanghai) CO LTD copyright notices. |
| [Arduino-ESP32](https://github.com/espressif/arduino-esp32/tree/2.0.17) | 2.0.17, PlatformIO package `3.20017.241212+sha.dcc1105b` | Statically linked Arduino core and libraries, [LGPL](licenses/third-party/Arduino-ESP32-LGPL-2.1.md) and component-specific terms. |
| [ESP-IDF](https://github.com/espressif/esp-idf/tree/v4.4.7) | 4.4.7 SDK packaged with the Arduino core | [Apache-2.0 root license](licenses/third-party/ESP-IDF-Apache-2.0.txt), with separate terms for components including vendor radio archives, FreeRTOS, [lwIP](https://github.com/espressif/esp-idf/tree/v4.4.7/components/lwip), [Mbed TLS](https://github.com/Mbed-TLS/mbedtls/releases/tag/v2.28.7), [TinyUSB](https://github.com/hathach/tinyusb), and [newlib](https://sourceware.org/newlib/COPYING.NEWLIB). |
| [Arduino-IRremote](https://github.com/Arduino-IRremote/Arduino-IRremote/tree/v4.6.0) | 4.6.0 | Build dependency, [MIT](licenses/third-party/IRremote-MIT.txt). |
| Radio trust anchors | Certificates embedded in the app and available in the optional Radio SD assets | Third-party public CA certificates. Retain their provenance and applicable redistribution terms. |

The build uses [PlatformIO](https://github.com/platformio/platform-espressif32/tree/v6.13.0), the pinned [Espressif Xtensa toolchain](https://github.com/espressif/crosstool-NG), and [esptool 4.11.0](https://github.com/espressif/esptool/releases/tag/v4.11.0). Linked toolchain runtime objects have component-specific terms. The optional USB client uses [pySerial](https://github.com/pyserial/pyserial/blob/v3.5/LICENSE.txt). [bmorcelli Launcher](https://github.com/bmorcelli/Launcher) is a separately installed application with its own license.
