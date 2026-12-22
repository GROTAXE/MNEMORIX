# MNEMORIX — Features & Applications

[Documentation home](../README.md) · [User guide](USER_GUIDE.md) · [Controls](CONTROLS.md) · [Documentation index](../README.md#documentation)

[Application directory](#application-directory) · [RECORD](#record) · [LIBRARY](#library) · [NETWORK](#network) · [SETTINGS and ABOUT](#settings-and-about) · [MMX PLAYER](#mmx-player) · [STOPWATCH](#stopwatch) · [ALARM](#alarm) · [TIMER](#timer) · [CLOCK](#clock) · [RGB STUDIO](#rgb-studio) · [DIAGNOSTICS, TIME STATUS, and ALERTS](#diagnostics-time-status-and-alerts) · [AUDIO REACTOR](#audio-reactor) · [MMX CONNECT](#mmx-connect) · [NOTES](#notes) · [RADIO](#radio) · [METRONOME](#metronome) · [System services](#system-services)

The default **Grid** layout shows up to six tiles per page in two rows of three. **Carousel** uses the same order and pixel icons, with one large selection flanked by its neighbors. The layout is set under **SETTINGS → Display & Interface → Main Menu Layout**. [Navigation keys](CONTROLS.md#main-menu).

| Page | Top row, left to right | Bottom row, left to right |
| --- | --- | --- |
| 01 | RECORD · LIBRARY · SYNC (N/A) | NETWORK · SETTINGS · ABOUT |
| 02 | MMX PLAYER · STOPWATCH · ALARM | TIMER · CLOCK · RGB STUDIO |
| 03 | DIAGNOSTICS · TIME STATUS · ALERTS | AUDIO REACTOR · MMX CONNECT · NOTES |
| 04 | RADIO · METRONOME | |

**SYNC (N/A)** is an informational tile. The Grid and Carousel both preserve its position.

| Grid, page 01 | Grid, page 04 | Carousel |
| --- | --- | --- |
| ![Six main menu tiles, with Record highlighted](../assets/screenshots/grid.png) | ![Radio and Metronome tiles on the fourth Grid page](../assets/screenshots/radio-and-metronome.png) | ![Carousel with Library highlighted between Record and Sync](../assets/screenshots/carousel.png) |

*Menu previews rendered from the firmware.*

## Application directory

| Tile | Category | Grid | What it does | Requirements |
| --- | --- | --- | --- | --- |
| [RECORD](#record) | Capture | 01, top left | Make a voice note | Microphone, writable microSD |
| [LIBRARY](#library) | Media | 01, top center | Manage voice notes and play local media | microSD, audio output |
| [NETWORK](#network) | Connectivity | 01, bottom left | Manage Wi-Fi and network time | Wi-Fi for online actions |
| [SETTINGS](#settings-and-about) | System | 01, bottom center | Set display, capture, time, and power preferences | Writable microSD for app settings |
| [ABOUT](#settings-and-about) | System | 01, bottom right | Show app and device information | Cardputer |
| [MMX PLAYER](#mmx-player) | Media | 02, top left | Serve local audio to a nearby browser | microSD web package, client with Wi-Fi |
| [STOPWATCH](#stopwatch) | Time | 02, top center | Measure elapsed time and record laps | microSD for CSV export |
| [ALARM](#alarm) | Time | 02, top right | Schedule a one-time or recurring alert | Set clock, writable microSD to retain alarms |
| [TIMER](#timer) | Time | 02, bottom left | Run a countdown with feedback | Cardputer |
| [CLOCK](#clock) | Time | 02, bottom center | Show a watch face and status widgets | Set clock for meaningful time |
| [RGB STUDIO](#rgb-studio) | Display | 02, bottom right | Preview and configure RGB patterns | Board RGB LED |
| [DIAGNOSTICS](#diagnostics-time-status-and-alerts) | System | 03, top left | Inspect device and storage information | Cardputer |
| [TIME STATUS](#diagnostics-time-status-and-alerts) | System | 03, top center | Review active time tools | Cardputer |
| [ALERTS](#diagnostics-time-status-and-alerts) | System | 03, top right | View active alerts and notification settings | Cardputer |
| [AUDIO REACTOR](#audio-reactor) | Audio | 03, bottom left | Visualize sound and drive the RGB LED | Microphone |
| [MMX CONNECT](#mmx-connect) | Connectivity | 03, bottom center | Transfer files over USB | microSD, data cable, trusted computer |
| [NOTES](#notes) | Writing | 03, bottom right | Edit and manage TXT and Markdown | Writable microSD |
| [RADIO](#radio) | Media | 04, top left | Listen to live MP3 stations | Wi-Fi and audio output, trusted time for HTTPS |
| [METRONOME](#metronome) | Time | 04, top center | Set tempo, meter, accents, and cues | microSD for saved configuration and presets |

## RECORD

Use **RECORD** when you want to watch the audio level or pause during a take. The recorder shows elapsed time, the selected quality, a waveform and level meter, and free space on the card. Press **Space** or **P** to pause or resume. Press **Enter** or **Del** to stop and wait for **MEMORY SAVED** before powering off. For a quick take, use [BtnG0 Quick Capture](USER_GUIDE.md#capture-and-review-voice).

![MNEMORIX manual recorder showing elapsed time, waveform, input level, storage space, and pause and stop keys](../assets/screenshots/voice-recorder.png)

*Recorder screen rendered from the firmware at 240 × 135 with sample audio levels.*

Recordings use mono 16-bit PCM WAV. Choose Low (8 kHz), Normal (16 kHz), or High (24 kHz) in **SETTINGS → Audio Quality**. **Manual record**, **Hold capture**, and **Toggle capture** each inherit the global preference by default and can use their own quality.

## LIBRARY

Browse saved recordings and open one with **Enter**. The detail screen offers playback, title and category editing, a checksum view, and deletion with confirmation. Use left or right in the Library to switch to **Playlist** and browse folders containing local WAV and MP3. Choose a track and press **Enter**. [Playback controls](CONTROLS.md#application-controls) · [Supported file formats](STORAGE.md#folders-and-formats).

## NETWORK

Open **Available networks** to scan, select an access point, and enter its credentials if prompted. Saved and trusted profiles, connection policy, and power controls are available under the same tile. **Network Time** can obtain time from an NTP server. [Connectivity](CONNECTIVITY.md#wi-fi-and-network-time).

## SETTINGS and ABOUT

**SETTINGS** groups display, audio, capture, time, storage, and power options. **ABOUT** shows the firmware version and device information. Use **Enter** or left and right to move through its pages. [Settings](SETTINGS.md).

## MMX PLAYER

Start the local media server from the tile. Connect the phone or computer to the displayed access point and use the player URL. The browser browses and plays music and any voice notes made available by the device. Browser audio plays through the client. The [MMX SD package](../assets/downloads/MMX-SD-PACKAGE.zip) installs the matching web files into the card. Review voice access and download permissions before connecting clients. [Installation and setup](CONNECTIVITY.md#mmx-player-over-wi-fi).

## STOPWATCH

With **Start / Pause** selected, press **Enter** to start or pause. Use **Lap / Split** while running, or open **Lap history** to review laps and export to a writable card. The app can hold up to 24 lap entries. Change time precision and LED feedback through its settings.

## ALARM

Use **Add alarm** or open one of the ten slots. Set the time, select once, daily, weekdays, weekends, or custom days, then select **Save alarm**. The editor also offers alert sound, duration, volume, and wake and snooze behavior. Set the clock first. Alerts depend on the app running and the selected power behavior.

## TIMER

Choose **Set duration**, save the duration, then press **Enter** on **Start / Pause**. Select **Restart**, **Reset**, or **Cancel** for explicit control. Timer settings include auto restart and sound, LED, and display behavior. Use **ALERTS** or the active alert screen to dismiss an alert.

## CLOCK

**CLOCK** on Grid page 02 opens the Clock Dashboard. Choose from **Digital Neon**, **Analog Classic**, **CRT Terminal**, **Minimal**, and **Cyber Dashboard**. Cyber Dashboard can show the running stopwatch, active countdown, next alarm, and pending notification.

Go to **SETTINGS → Home Screen & Clock → Watch face & colors**. Use left or right on **Watch face** and set the accent, background, date, and seconds as desired. Press **Del** to return to the **Home Screen & Clock** menu. Choose **Preview watch face** to see the current draft. Press a key to return and select **Save changes**. Startup and wake destinations and other indicators have their own options in the same menu.

With the clock unset, use **Tab** from the dashboard or open **Date & Time** from Settings. [Watch face gallery](../README.md#clock-and-watch-faces).

## RGB STUDIO

Use **Animation library** to preview patterns or **Custom sequences** to assemble colors and transitions. Use **Event animations** to associate a pattern with actions such as capture and wake, and **Ambient mode** to configure dashboard lighting. Choose **Save changes** to apply the draft. Recording, alerts, and low battery conditions can take precedence over decorative effects.

## DIAGNOSTICS, TIME STATUS, and ALERTS

**DIAGNOSTICS** opens device information and status pages. **TIME STATUS** lists the active stopwatch, countdown, and next alarm. **ALERTS** opens notification controls. During an active alert, **Enter** dismisses it and **Space** snoozes an eligible alarm. Storage checks live in **SETTINGS → Storage & Recovery**.

## AUDIO REACTOR

Select **START** to enable the microphone and view live sound. Available displays include oscilloscope, spectrum analyzer, radial view, analog and digital VU meters, and a spectrogram. Settings provide sensitivity, visual theme, reactive lighting, and display or LED output. The live visualizer uses microphone input and does not create an audio file. Exit the live view to stop it.

## MMX CONNECT

Use **START** to open a USB file-transfer session. The default **MNEMORIX Directory** scope exposes files below `/MNEMORIX` through the USB serial client. **Full SD Card** is a separately confirmed USB drive mode. Stop the session and wait for the SD-ready status before returning to file-based apps. [USB setup](CONNECTIVITY.md#mmx-connect-over-usb).

## NOTES

Use **+ New note** to start a document, **Open notes** to browse, **Recent note** to reopen the last document, and **Search** to find a filename. Save with **Fn+S**. Format, editor appearance, automatic save, sorting, and naming are set under **NOTES → Settings**. The editor handles TXT and Markdown as text files up to 16 KiB. [Note controls](CONTROLS.md#notes-editor) · [File handling](STORAGE.md).

## RADIO

Connect to Wi-Fi through **Network**. Open **Stations**, **Favorites**, **My Stations**, or **Radio Browser**, then select a compatible MP3 stream. Store station settings and favorites on microSD. HTTPS playback and directory requests require a trusted clock. Station availability, transport, and audio format depend on the provider. [Radio connectivity](CONNECTIVITY.md#radio).

## METRONOME

Open **METRONOME** and press **Space** to start or stop. Set 20–300 BPM with the arrows, numeric entry, or **B** for tap tempo. **Enter** opens Rhythm, Sound, RGB LED, Display, Presets, and Power / save. Customize beat accents and rests, subdivision, click profile, light pattern, and visual cues. Use **P** for three named preset slots. Exiting the app stops the beat. A card is required to retain settings and presets.

| Beat dots | Pendulum |
| --- | --- |
| ![Metronome preview showing beat dots and tempo](../assets/screenshots/metronome-dots.png) | ![Metronome preview showing a pendulum and output indicators](../assets/screenshots/metronome-pendulum.png) |

*Metronome previews rendered from the firmware.*

## System services

Quick Capture, screen dimming and wake, audio routing, the RGB indicator, SD recovery, and device time are shared across applications. A recording or alert can preempt media or the metronome. When the card is busy, stop the active recorder, media server, USB transfer, or recovery before opening another file workflow. [Controls](CONTROLS.md) · [Settings](SETTINGS.md).
