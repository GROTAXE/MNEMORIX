# Storage and files

[Documentation home](../README.md) · [USB transfer](CONNECTIVITY.md#mmx-connect-over-usb) · [Privacy](PRIVACY.md) · [Documentation index](../README.md#documentation)

[Folders and formats](#folders-and-formats) · [Backup and recovery](#backup-and-recovery)

Use a writable FAT32 microSD card. Insert or remove it while the device is powered off. After startup, look for SD capacity on the home screen and use **SETTINGS → Storage & Recovery** to check the mount and run the write test.

## Folders and formats

Paths below are relative to the card root.

| Path | Contents |
| --- | --- |
| `/MNEMORIX/RECORDINGS/` | Voice recordings as mono 16-bit WAV at 8, 16, or 24 kHz and matching JSON metadata. Keep each pair together when backing up. |
| `/MNEMORIX/Notes/` | TXT and MD documents. The editor limit is 16 KiB per document. |
| `/MNEMORIX/MMX/MUSIC/` | Music files and subfolders. Use MP3 Layer III or 16-bit PCM WAV, mono or stereo, 8–48 kHz. |
| `/MNEMORIX/MMX/WEB/` | Matching offline browser frontend for MMX PLAYER, including its manifest and assets. |
| `/MNEMORIX/RADIO/` | `stations.json` catalog, `user.json` preferences, and optional `radio_ca.pem` trust anchors. |
| `/MNEMORIX/TIME/` | Stopwatch lap exports in CSV. |
| `/MNEMORIX/CONFIG/` | Device settings, saved Wi-Fi profile metadata, and configuration backups. |
| `/MNEMORIX/{TEMP,RECOVERY,SYSTEM,QUEUE,LOGS}/` | Working data, recovery files, device state, and storage diagnostics. |

Use short readable filenames and subfolders when organizing music. The local browser can list up to 128 entries per folder, subject to its filename storage limit.

## Backup and recovery

Wait for **MEMORY SAVED** after recording or **SAVED** in the Notes editor. Stop playback and active transfers, then power off before using a card reader. Copy the full **MNEMORIX** directory and keep the last known working settings backup when updating. Review the [privacy implications](PRIVACY.md) before sharing any backup.

After interrupted recording, review **Storage & Recovery → Run Recovery**. Recoverable files may appear in the recording library after recovery. Keep an untouched copy of the card if the app reports a write or filesystem error. Notes has a separate recovery prompt for interrupted saves.
