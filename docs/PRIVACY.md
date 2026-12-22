# Privacy and data handling

[Documentation home](../README.md) · [Connectivity](CONNECTIVITY.md) · [Storage](STORAGE.md) · [Documentation index](../README.md#documentation)

| Activity | Data handled |
| --- | --- |
| Recording and Notes | Audio, text, file names, titles, categories, and available time metadata are written to microSD. A person with the card can read the files. |
| Stored configuration | Preferences and Wi-Fi network metadata, including names and any pinned access point identifiers, can be stored on the card. Wi-Fi station passwords used to join networks are kept for the active session in memory. |
| MMX PLAYER | The access point lets connected browser clients view shared file listings and read media over local HTTP, subject to session permissions. Voice sharing is On by default on fresh settings, while downloads default Off. The access point key is held in device flash. |
| Trusted Device | The device stores trusted-peer information and BLE bonding data in device flash. It reads a time sample and associated time information from the peer's Current Time Service. |
| Network Time | NTP requests go to configured servers over the selected network. The default primary server is `pool.ntp.org`. |
| Radio | Station hosts receive stream requests. Radio Browser receives directory queries and search terms. Optional directory click reporting tells the directory which station was selected. |
| USB transfer | A connected computer can read audio and other accessible files in Directory mode. With Full SD Card selected, it can read and write the entire card. |

Use **MMX PLAYER → Settings → Libraries** to turn off voice sharing when not needed, and stop the server after listening. Use **Trusted Device → Forget device** to remove trust for a phone. Keep private recordings, notes, metadata, network names, and device identifiers out of backups or diagnostics you share publicly.
