# Installation and updates

[Documentation home](../README.md) · [Compatibility](COMPATIBILITY.md) · [Storage](STORAGE.md) · [Documentation index](../README.md#documentation)

[Requirements](#requirements) · [Verify the application image](#verify-the-application-image) · [Install from Launcher](#install-from-launcher) · [Install the MMX Player web files](#install-the-mmx-player-web-files) · [Update or recover](#update-or-recover) · [Build from source](#build-from-source)

## Requirements

Use a Cardputer K132 with bmorcelli Launcher already installed, a writable FAT32 microSD card, and an existing application slot large enough for the image. See [Compatibility](COMPATIBILITY.md) for other board variants. Back up the entire card before installation or updates.

The Launcher Edition build reports `v0.1.0-dev.25`. Its complete app image is **1,571,984 bytes**. Check the actual slot size in Launcher's partition view or Partition Manager. If the size is unknown, the slot is too small, or Launcher would overwrite another application, stop before installing it.

## Verify the application image

Use the app-only `.bin` and its matching SHA-256 checksum. Compare the digest to the checksum for this build.

```text
dc9a6b163434df3da99ecc5a1ba6b022180ad895896143022144c24d6b247ee4
```

With a matching checksum file, run `shasum -a 256 -c <filename>.sha256` in the same folder. On Windows, use `Get-FileHash <filename>.bin -Algorithm SHA256` and compare the entire digest. A locally rebuilt image should be checked against its own generated checksum.

## Install from Launcher

1. Copy the application `.bin` to the card and insert the card into the powered-off Cardputer.
2. Start the existing Launcher, open **SD**, select the image, and choose the install action shown by your Launcher version. Keep the existing bootloader and partition layout.
3. Open MNEMORIX with **BtnG0** released. You will see the [MNEMORIX startup screen](../assets/screenshots/boot-wordmark.png). Check **ABOUT** for the firmware version and the home screen for microSD status. [Getting started](GETTING_STARTED.md).
4. To return to Launcher, finish any active recording and save open notes, then power-cycle, and press **Enter** at Launcher's startup screen. Follow the configured return gesture if your Launcher uses a different boot setting. [Launcher SD and boot controls](https://github.com/bmorcelli/Launcher/wiki/Functionalities-explained).

## Install the MMX Player web files

For browser playback, extract the [MMX SD package](../assets/downloads/MMX-SD-PACKAGE.zip) and merge its `MNEMORIX/MMX` folder into the root-level `MNEMORIX` folder on your microSD card. [Verify the folder structure and start MMX Player](CONNECTIVITY.md#mmx-player-over-wi-fi).

## Update or recover

Keep a copy of the previous image and back up `/MNEMORIX` before updating. Repeat the image verification and slot check. Keep existing recordings, notes, settings, and web assets on the SD card. A newer settings format may affect a rollback, so pair the previous image with its corresponding settings backup. If the app fails to start, return to Launcher and select the prior working application where available.

## Build from source

In a matching source checkout, use the dependencies pinned in `firmware/platformio.ini`. Run the app build from the checkout root:

```sh
pio run -d firmware -e launcher
```

Use the generated `firmware/.pio/build/launcher/firmware.bin` as the application image. The build's reference partition file and configured size budget are host build inputs. Launcher controls installation into the actual device slot. The build uses selected USB audio sources and headers alongside `firmware/`, so keep their paths from the matching source snapshot.
