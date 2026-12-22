# Connectivity

[Documentation home](../README.md) · [Privacy](PRIVACY.md) · [Troubleshooting](TROUBLESHOOTING.md) · [Documentation index](../README.md#documentation)

[Wi-Fi and network time](#wi-fi-and-network-time) · [MMX Player over Wi-Fi](#mmx-player-over-wi-fi) · [Radio](#radio) · [Bluetooth time](#bluetooth-time) · [Wired headphones on Cardputer K132](#wired-headphones-on-cardputer-k132) · [MMX CONNECT over USB](#mmx-connect-over-usb)

## Wi-Fi and network time

Open **NETWORK → Wi-Fi radio** to enable the radio. In **Available networks**, scan, choose a network, enter its password if needed, and confirm the connection. Check that the device obtained an IP address. Saved network entries let you keep profile metadata and change connection policy.

Open **Network Time → Sync now** to request time from the configured NTP service. Review the result and confirm it for TLS when prompted. Date & Time also supports manual time and UTC offset. Use the radio switch to stop Wi-Fi activity.

## MMX Player over Wi-Fi

MMX Player serves the Cardputer's microSD library to a browser over its local access point. The phone or computer plays the audio through its own output. The browser player uses the web files supplied with Launcher Edition on the microSD card.

### Install the web files

1. Install the Launcher Edition application on your Cardputer. See [Installation](INSTALLATION.md).
2. On your computer, extract [MMX-SD-PACKAGE.zip](../assets/downloads/MMX-SD-PACKAGE.zip) and merge the included `MNEMORIX/MMX` folder into `MNEMORIX` at the root of a FAT32 microSD card. Keep any existing recordings and settings on the card. The same web files are available under `sd-package/MNEMORIX/MMX/WEB/` in a matching source checkout. [Archive checksum](../assets/downloads/MMX-SD-PACKAGE.zip.sha256).
3. Confirm that the card has the paths below. The player checks for the `MMX-WEB/1` manifest and the required web files. Put music in `MUSIC/`. You can organize it in subfolders.

```text
MNEMORIX/
└── MMX/
    ├── MUSIC/
    └── WEB/
        ├── index.html
        ├── player.css
        ├── player.js
        ├── manifest.txt
        └── assets/
            └── cassette.svg
```

### Start a session and play

1. Open **MMX PLAYER** in the top-left tile of Grid page 02. Select **START** and allow local Wi-Fi when prompted. Wait for **SERVER READY**. If the screen shows **SD PACKAGE NEEDED**, correct the `WEB` folder and restart MMX.
2. On the Cardputer choose **SET → Connection Information**. Use **Wi-Fi connection QR** or reveal the password to join the Cardputer network from your phone or computer. Stay connected if the operating system reports that the network has no internet access.
3. Use **Player URL QR** or open the player URL shown by the Cardputer. Choose **Music Library** or **Voice Memories** and tap a track. The browser can seek, build a queue, shuffle or repeat, and search or sort the list.
4. To change voice sharing or download permissions, stop MMX, open **SET**, change **Libraries → Share voice notes** or **Media Server Settings → Allow downloads**, choose **Save changes**, and start MMX again. Voice sharing is On and downloads are Off on fresh settings.
5. Select **STOP** on the Cardputer to close the streams and access point. **SET → Security → Disconnect web clients** closes active browser connections. Leaving the tile stops the server on fresh settings.

The default access point name is `MNEMORIX-MEDIA`. The password-protected Wi-Fi connection serves the player over local HTTP, with a default limit of one associated client. Opening the access point can interrupt the Cardputer's existing Wi-Fi connection. The app can restore that connection when the session ends.

## Radio

Open **RADIO → Network** and connect to Wi-Fi. Press **Del** to return to Radio, then choose **Stations**, **Favorites**, **Radio Browser**, or a source in **My Stations**. Internet streams and directory search use network access. Set a trusted date and time for HTTPS. With plain HTTP disabled, use station URLs that support HTTPS. Live MP3 playback and MMX PLAYER use different Wi-Fi modes. Stop the browser session before starting Radio.

## Bluetooth time

In **SETTINGS → Date & Time**, save or cancel edits and press **Tab**. Choose **Pair New Device** in **Trusted Device**. The peer must initiate the BLE connection and expose the Bluetooth Current Time Service. Compare the displayed codes, then confirm only if they match. Look for **SYNCED**. Use **Sync Now** for a later reading or **Forget device** to revoke trust. When the peer has no compatible service, set the time manually or use Network Time.

## Wired headphones on Cardputer K132

Use wired 3.5 mm headphones with an active USB-C audio adapter containing a DAC. This guide applies to the original **M5Stack Cardputer (K132)**. The adapter needs **USB Audio Class 1.0** playback at **48 kHz, stereo, 16-bit PCM**. Accessory compatibility depends on the adapter's USB capabilities and power requirements. If the DAC requires bus power, use an externally powered USB audio setup compatible with the adapter. The firmware option changes the USB data role. [Cardputer K132 schematic](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/481/Sch_M5Cardputer.pdf).

1. Save your work, finish active recording and USB transfers, and disconnect the computer from the Cardputer's USB-C port. If you see **Finish active job first**, stop the active session and retry.
2. Select **SETTINGS → Sound Feedback → Media output**. Press **Enter** to show the confirmation and **Enter** again to restart. The value becomes **USB headphones**.
3. Connect the DAC and plug the headphones into its 3.5 mm jack. Open **SETTINGS → Sound Feedback** and check **USB test tone**. An attached DAC is shown as `DAC` followed by its device ID. If you still see **Waiting for DAC**, check the USB data connection, DAC power, and audio format support.
4. On **USB test tone**, press **Enter** to play a brief 440 Hz tone in the left channel and then the right. Open **LIBRARY → PLAYLIST** for music, or play a voice recording from **LIBRARY**. **RADIO** uses the same media output. Use **−** and **=** to adjust USB playback volume during playback.

The USB-C port is used for audio in **USB headphones** mode. To use the built-in speaker or **MMX CONNECT**, return to **Media output** and press **Enter** twice to restart into **Speaker / device**. A full power cycle also restores the default speaker mode.

## MMX CONNECT over USB

1. Save current work. Open **MMX CONNECT** and use a data-capable USB-C cable and a trusted computer. Select **MNEMORIX Directory** and press **Enter** on **START**.
2. Use the matching serial client `tools/mmx_connect.py` from the source distribution and pySerial 3.5. Select the USB serial port assigned by the operating system. For example, with `MNX_PORT` set to the actual port:

```sh
python3 tools/mmx_connect.py --port "$MNX_PORT" ls MMX/MUSIC
python3 tools/mmx_connect.py --port "$MNX_PORT" put Song.mp3 MMX/MUSIC/Song.mp3
python3 tools/mmx_connect.py --port "$MNX_PORT" eject
```

3. Wait for **Ejected / SD ready** before opening Library or starting another application that uses the card.

**Full SD Card** is an explicit USB mass-storage mode that gives the computer read and write access to the whole card, including Launcher files. Keep a backup. Use the computer's safe-eject action before ending the session on the Cardputer, and cancel any prompt to format or initialize the card. Directory mode hides CONFIG, SYSTEM, and TEMP, and exposes RECORDINGS, LOGS, QUEUE, and RECOVERY as read-only. It accepts paths relative to `/MNEMORIX` and refuses to overwrite an existing destination file. The two USB roles, file transfer and USB audio output, are mutually exclusive.
