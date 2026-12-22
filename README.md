# :MNEMORIX:

![MNEMORIX Personal Memory Terminal wordmark with a magenta waveform on a dark background](assets/branding/github-banner.png)

[![Release rc-0.1.0.a](assets/branding/release-badge.svg)](CHANGELOG.md#rc-010a) · [![Target Cardputer K132/ADV](assets/branding/hardware-badge.svg)](docs/COMPATIBILITY.md) · [![License PolyForm Noncommercial](assets/branding/license-badge.svg)](LICENSE) · [![Launcher Edition](assets/branding/launcher-badge.svg)](docs/INSTALLATION.md) · [![MMX Player over Wi-Fi](assets/branding/mmx-player-badge.svg)](#mmx-player-on-your-phone)

**A personal memory terminal for M5Stack Cardputer.**

Capture a thought with one button, type a note on the built-in keyboard, or listen to a track through the Cardputer speaker. MNEMORIX brings a voice recorder, notebook, audio player, and time tools into a pixel interface built for the 240 × 135 display. Recordings, notes, and music live on removable microSD. You can record, write, and listen to local files without Wi-Fi.

[Recorder](#voice-recorder) · [Player](#library-and-player) · [MMX Player](#mmx-player-on-your-phone) · [Notes](#notes) · [Metronome](#metronome) · [Clock faces](#clock-and-watch-faces) · [Time tools](#stopwatch-timer-and-alarms) · [Settings](#settings) · [Get started](#get-started) · [Documentation](#documentation) · [Release and license](#release-and-license)

## Voice recorder

**Hold to record. Release to save.** On fresh settings, **BtnG0** starts Quick Capture when held. Use it for a passing idea, a field note, or a spoken reminder. The default **T** shortcut toggles recording when you want to set the Cardputer down during a take.

![RECORD screen with elapsed time, waveform, input level, storage space, and pause and stop controls](assets/screenshots/voice-recorder.png)

Open **RECORD** for a longer take with on-screen levels, elapsed time, and available card space. Press **Space** to pause or resume and **Enter** to finish. Takes save as standard 16-bit mono WAV at **8, 16, or 24 kHz**. When **MEMORY SAVED** appears, open **LIBRARY** to listen, give the recording a title, or assign a category. [Recorder controls and audio quality](docs/FEATURES.md#record).

## Library and player

**LIBRARY** keeps voice recordings and your music collection within the same screen. Open **VOICE NOTES** to revisit a take or move right to **PLAYLIST** to browse the WAV and MP3 files on your microSD card.

| Playlist browser | Now playing |
| --- | --- |
| ![Playlist browser showing WAV and MP3 files from microSD](assets/screenshots/playlist.png) | ![Local player showing track metadata, volume, and playback progress](assets/screenshots/music-player.png) |

Select a track with **Enter**. Use **Space** to pause, left and right to seek ten seconds at a time, and up and down to change tracks. The player displays track information when available and uses the built-in speaker for local listening. [Supported formats and folders](docs/STORAGE.md#folders-and-formats) · [Playback controls](docs/CONTROLS.md#application-controls).

### Wired headphones on Cardputer K132

The original **M5Stack Cardputer (K132)** can play music, voice recordings, and live **RADIO** through wired headphones using a compatible **USB-C to 3.5 mm adapter with a built-in DAC**.

1. Disconnect the computer from the Cardputer's USB-C port and finish any active recording or transfer.
2. Open **SETTINGS → Sound Feedback → Media output**. Press **Enter**, then press **Enter** again to confirm the restart into **USB headphones** mode.
3. Connect the DAC and headphones. Return to **Sound Feedback**, wait for **USB test tone** to show `DAC` and its device ID, then press **Enter** to hear the left channel followed by the right. Play a track from **LIBRARY → PLAYLIST** to begin listening.

Use the same **Media output** setting and confirm the restart to return to **Speaker / device** and USB file transfer. Check the [DAC and power requirements](docs/CONNECTIVITY.md#wired-headphones-on-cardputer-k132) if the adapter is not detected.

## MMX Player on your phone

**MMX PLAYER** turns the Cardputer's microSD library into a local browser player. Browse folders, search by title, artist, or category, and add tracks to the queue. Playback, seeking, shuffle, and repeat are controlled in the browser. Audio plays through the phone or computer, including headphones or speakers connected to it.

![MMX Player in a browser with the cassette deck, playback controls, and Music Library](assets/screenshots/mmx-browser-player.png)

*The included web interface running in a browser with sample tracks.*

1. **Install the web files.** Extract [MMX-SD-PACKAGE.zip](assets/downloads/MMX-SD-PACKAGE.zip) and merge its `MNEMORIX/MMX` folder into `MNEMORIX` at the root of the FAT32 microSD card. Check that `/MNEMORIX/MMX/WEB/index.html` is in place, and put your WAV or MP3 music in `/MNEMORIX/MMX/MUSIC/`.
2. **Start MMX Player.** On Grid page 02, open **MMX PLAYER** and select **START**. Confirm local Wi-Fi if prompted, then wait for **SERVER READY**.
3. **Connect and listen.** Open **SET → Connection Information** for the Wi-Fi details and player URL QR code. Join the Cardputer's Wi-Fi on your phone or computer, open the player URL, and select a track in **Music Library** or **Voice Memories**.

Use **SET → Libraries → Share voice notes** to choose whether connected clients can see **Voice Memories**. Stop MMX before saving this setting, then start a new session. Select **STOP** on the Cardputer when finished. [Full installation and access guide](docs/CONNECTIVITY.md#mmx-player-over-wi-fi).

### Internet radio

**RADIO** streams live MP3 stations over a Wi-Fi connection. Browse presets or the online directory, keep favorites, and return to the station list from **Now Playing**. HTTPS streams need a trusted clock. [Connect and listen](docs/CONNECTIVITY.md#radio).

| MMX PLAYER on Cardputer | RADIO |
| --- | --- |
| ![MMX PLAYER on Cardputer showing the server status and Start and Set controls](assets/screenshots/mmx-player.png) | ![Radio Now Playing screen showing a station and its live stream status](assets/screenshots/radio-playing.png) |

## Notes

Write a checklist, an outline, or a few lines you want to carry with you. **NOTES** saves plain-text and Markdown files on microSD, so you can open them on a computer later. Use **Recent note** to return to the last document or **Search** to find a note by name.

![Markdown note open in the built-in editor with a sample field checklist and the Fn+S save hint](assets/screenshots/notebook-editor.png)

Press **Fn+S** to save. Set the text size, word wrap, colors, and autosave interval in **NOTES → Settings**. With Quick Capture enabled, you can use **BtnG0** to make a voice recording and return to the note you were editing. [Notes settings and controls](docs/FEATURES.md#notes).

## Metronome

Set a tempo from **20 to 300 BPM**, tap **B** to find the pulse, and press **Space** to start. Choose a time signature and subdivision, then set the accents or rests within each bar. Save up to **three named presets** for rhythms you use often.

| Beat dots | Pendulum |
| --- | --- |
| ![Metronome showing beat dots, tempo, meter, and active cues](assets/screenshots/metronome-dots.png) | ![Metronome showing its pendulum view](assets/screenshots/metronome-pendulum.png) |

Choose from six click sounds and set the sound, RGB light, and display cues independently. Use beat dots to follow the bar, a pendulum to watch the pulse, or sound alone. [Metronome setup and controls](docs/FEATURES.md#metronome).

## Clock and watch faces

**CLOCK** has five built-in watch faces. **Digital Neon** is the default. **Analog Classic** puts hands on a dial, **CRT Terminal** uses a terminal-style display, **Minimal** emphasizes the time, and **Cyber Dashboard** shows live widgets for the stopwatch, countdown, and next alarm.

| Digital Neon | Analog Classic | CRT Terminal |
| --- | --- | --- |
| ![Digital Neon watch face with cyan clock digits and date](assets/screenshots/watch-digital-neon.png) | ![Analog Classic watch face with hands and a digital time readout](assets/screenshots/watch-analog-classic.png) | ![CRT Terminal watch face with green clock digits and scanlines](assets/screenshots/watch-crt-terminal.png) |

| Minimal | Cyber Dashboard |
| --- | --- |
| ![Minimal watch face with large digits and a compact date](assets/screenshots/watch-minimal.png) | ![Cyber Dashboard showing time plus countdown, stopwatch, and alarm widgets](assets/screenshots/watch-cyber-dashboard.png) |

Open **SETTINGS → Home Screen & Clock → Watch face & colors** and use left or right on **Watch face**. Adjust the accent, background, or date display in the same menu. Press **Del** to return, choose **Preview watch face** to see it, then use **Save changes**. Open **CLOCK** on Grid page 02. [Clock settings](docs/FEATURES.md#clock).

## Stopwatch, timer, and alarms

| Stopwatch | Countdown timer | Alarm clock |
| --- | --- | --- |
| ![Stopwatch running with centisecond precision and two lap splits](assets/screenshots/stopwatch.png) | ![Countdown timer with remaining time and a circular progress indicator](assets/screenshots/timer.png) | ![Alarm list showing example wake-up and reminder slots](assets/screenshots/alarm.png) |

- **STOPWATCH** measures elapsed time and keeps up to **24 lap entries**. Review splits in **Lap history** or export them as CSV to microSD.
- **TIMER** runs a countdown for focus sessions or other timed tasks. Choose a duration and set the sound, display, or LED cue for when it ends.
- **ALARM** provides **ten slots** for one-time or repeating alerts. Set weekdays or a custom schedule, choose a sound, and configure snooze and wake behavior. Check **Date & Time** before relying on an alarm.

[Clock and time tools](docs/FEATURES.md#stopwatch) · [Time and notification settings](docs/SETTINGS.md).

## Main menu

| Grid · Main menu page 01 | Carousel |
| --- | --- |
| ![Main menu Grid with six tiles and Record highlighted](assets/screenshots/grid.png) | ![Carousel focused on Library, with Record and Sync on either side](assets/screenshots/carousel.png) |

**Grid** is the default layout. It shows up to six tiles per page. Press **Tab** to change pages, use the printed arrow keys to select a tile, and press **Enter** to open it. **Carousel** puts one application in focus and shows its neighbors on either side. Switch layouts under **SETTINGS → Display & Interface → Main Menu Layout**.

| Grid page | Where to find each tool |
| --- | --- |
| **01** | **RECORD** and **LIBRARY** for voice capture and local playback |
| **02** | **MMX PLAYER**, **STOPWATCH**, **ALARM**, **TIMER**, **CLOCK**, and **RGB STUDIO** |
| **03** | **AUDIO REACTOR**, **MMX CONNECT**, and **NOTES** alongside system status tools |
| **04** | **RADIO** and **METRONOME** |

[Full application directory](docs/FEATURES.md#application-directory).

## Settings

Open the **SETTINGS** tile on Grid page 01. Use up and down to select a category, **Enter** to open it, and **Del** to go back. Left and right adjust supported values. On preview screens such as **Brightness**, **Enter** saves the change.

| Settings menu | Device Settings | Brightness preview |
| --- | --- | --- |
| ![Settings category list with Display and Interface highlighted](assets/screenshots/settings-main.png) | ![Device Settings showing device name, speaker volume, and startup options](assets/screenshots/settings-device.png) | ![Brightness preview with percentage, adjustment bar, and Save and Cancel controls](assets/screenshots/settings-brightness.png) |

- **Device Settings** changes the device name, speaker volume, startup sound, UI sounds, and boot animation.
- **Display & Interface** sets brightness, the main menu layout, and display timeouts. **Home Screen & Clock** controls the watch face and behavior at startup and wake.
- **Quick Capture**, **Audio Quality**, and **Sound Feedback** set the recording controls, sample rate, and audio cues. **Power Management** and **Storage & Recovery** cover standby, battery status, and microSD checks.

[Full settings reference](docs/SETTINGS.md).

## Light and file transfer

| Audio Reactor | MMX CONNECT |
| --- | --- |
| ![Audio Reactor displaying live spectrum bands](assets/screenshots/spectrum.png) | ![MMX CONNECT screen with the scoped MNEMORIX Directory mode selected](assets/screenshots/usb.png) |

- **AUDIO REACTOR** turns live microphone input into an oscilloscope, spectrum analyzer, VU meter, or other visual display. **RGB STUDIO** lets you preview animations and assign light cues to actions such as recording and waking the device.
- **MMX CONNECT** transfers files over USB. Use **MNEMORIX Directory** with the serial client to access supported project folders. Full-card mode requires a separate confirmation. [USB setup](docs/CONNECTIVITY.md#mmx-connect-over-usb).

*Cardputer screens are rendered from the firmware with example data.*

## Get started

The previous Launcher Edition build passed on-device acceptance on **M5Stack Cardputer (K132)**, including sound output and audio playback. The project owner has also accepted the rc-0.1.0.a image on K132. It requires an existing **bmorcelli Launcher** installation, a suitable application slot, and a **FAT32 microSD** card for files and settings. [Check compatibility](docs/COMPATIBILITY.md).

1. Follow [Installation](docs/INSTALLATION.md) to verify the app image and check the available Launcher slot.
2. Open **SETTINGS → Date & Time** and set your local time.
3. On fresh settings, hold **BtnG0** until capture starts. Release to save, then open **LIBRARY** and press **P** on the saved take.

## Documentation

| | |
| --- | --- |
| **Explore** | [Product overview](docs/OVERVIEW.md), [Application directory](docs/FEATURES.md), [Hardware](docs/HARDWARE.md) |
| **Use** | [Getting started](docs/GETTING_STARTED.md), [User guide](docs/USER_GUIDE.md), [Controls](docs/CONTROLS.md), [Settings](docs/SETTINGS.md) |
| **Connect and manage files** | [Connectivity](docs/CONNECTIVITY.md), [Storage](docs/STORAGE.md), [Privacy](docs/PRIVACY.md) |
| **Get help** | [Compatibility](docs/COMPATIBILITY.md), [Troubleshooting](docs/TROUBLESHOOTING.md), [FAQ](docs/FAQ.md) |

## Release and license

Documentation version **rc-0.1.0.a** covers the Launcher Edition build identified as `v0.1.0-dev.25` in **ABOUT**. [Changelog](CHANGELOG.md).

The project owner's original work is distributed under the [PolyForm Noncommercial License 1.0.0](LICENSE). Third-party rights and terms are described in [Copyright](COPYRIGHT.md) and [Third-party notices](THIRD_PARTY_NOTICES.md). See also [Trademarks](TRADEMARKS.md), [Commercial licensing](docs/COMMERCIAL_LICENSING.md), and [Contributing](CONTRIBUTING.md).
