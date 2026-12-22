# Troubleshooting

[Documentation home](../README.md) · [Installation](INSTALLATION.md) · [Controls](CONTROLS.md) · [Documentation index](../README.md#documentation)

[Storage and startup](#storage-and-startup) · [Network and media](#network-and-media)

## Storage and startup

| Symptom | Check |
| --- | --- |
| Launcher cannot install the app | Check the image checksum, board model, and size of the existing Launcher slot. The app image requires 1,571,984 bytes. |
| SD unavailable or save fails | Confirm the card is FAT32 and has space. Exit MMX CONNECT and stop the media server. In **Storage & Recovery**, use mount retry and the write test. |
| A take was interrupted | Review **Storage & Recovery** before recording again. Keep a backup of the card if it reports read or write errors. |
| A note cannot open | Check `/MNEMORIX/Notes`, ensure the extension is TXT or MD, and check the 16 KiB editor limit. Exit active card sharing and transfer sessions. |
| A track is absent | Check `/MNEMORIX/MMX/MUSIC` and the WAV or MP3 format. If the folder listing reaches its limit, move tracks into subfolders. |

## Network and media

| Symptom | Check |
| --- | --- |
| Wi-Fi scan or connection fails | Enable the radio, check that the policy permits the connection, and rescan. Re-enter the credentials if needed. Confirm association and an IP address. |
| Radio says to set trusted time | Set the clock and UTC offset manually or complete and confirm **Network Time**. Use an HTTPS MP3 station with a supported certificate chain. |
| MMX PLAYER says SD package needed | Check that the matching web files and manifest are under `/MNEMORIX/MMX/WEB/`. |
| The browser switches off the MMX network | Rejoin the Cardputer access point, choose to stay connected, and use the exact URL or QR shown on the device. |
| The phone pairs but no time appears | Verify that it exposes Current Time Service. Return to manual or Network Time if the peer lacks a compatible service. |
| USB transfer reports busy | Wait for recording or recovery, stop Audio Reactor, and select the speaker if a USB audio output is active. Check the data cable and close other applications using the serial port. |
| Playback is silent on K132 | Open **SETTINGS → Device Settings** and raise **Speaker volume**. If **Media output** was set to USB, select the speaker under **Sound Feedback**, then reopen the track. |
| No alarm sounds | Confirm the clock and saved alarm time, recurrence, volume, and wake settings. Keep the application running. |
