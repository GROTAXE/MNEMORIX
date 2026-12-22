# MNEMORIX overview

[Documentation home](../README.md) · [Getting started](GETTING_STARTED.md) · [Features and applications](FEATURES.md) · [Documentation index](../README.md#documentation)

[A thought you can keep](#a-thought-you-can-keep) · [Listening and timing](#listening-and-timing) · [The interface](#the-interface) · [What you need](#what-you-need)

**MNEMORIX is a personal memory terminal that runs on an M5Stack Cardputer.** It uses the Cardputer's button, keyboard, screen, microphone, and speaker to capture, organize, and play back what you want to keep. A recorded thought becomes a WAV file. A typed note becomes a TXT or Markdown file. Both are stored on a removable microSD card.

## A thought you can keep

Hold **BtnG0** when a thought comes to mind. Release the button to finish the take, and open **LIBRARY** later to listen, give it a title, or assign a category. For a longer session, open **RECORD** and use **Space** to pause while you collect your thoughts. If the words are already in your head, open **NOTES** and type them. Press **Fn+S** to save.

![RECORD screen with an elapsed timer, live waveform area, level meter, and stop and pause controls](../assets/screenshots/voice-recorder.png)

*The firmware's recorder screen rendered with sample audio levels.*

## Listening and timing

Put WAV or MP3 files on the card and choose a track in **LIBRARY → Playlist**. Use the speaker for local listening, join a Wi-Fi network for **RADIO**, or start **MMX PLAYER** to listen to shared media through a nearby phone or computer. Recording, writing, local playback, and the time tools work without a network.

Open **CLOCK** for a watch face with device status. **STOPWATCH** keeps lap history, **TIMER** runs a countdown, and **ALARM** schedules a reminder. **METRONOME** adds tap tempo, custom accents, and optional visual and RGB cues for practicing a rhythm.

## The interface

The default **Grid** groups applications across four pages. **Carousel** puts one icon in focus with its neighbors on either side. Both are designed for the Cardputer's small screen and physical keyboard. Use the printed arrow keys to navigate, **Enter** to open, and **Del** to go back. Switch layouts under **SETTINGS → Display & Interface → Main Menu Layout**.

| Grid | Carousel |
| --- | --- |
| ![MNEMORIX Grid with Record, Library, and Settings visible](../assets/screenshots/grid.png) | ![MNEMORIX Carousel focused on Library](../assets/screenshots/carousel.png) |

## What you need

Launcher Edition runs through an existing bmorcelli Launcher installation. The previous build passed on-device acceptance on the **M5Stack Cardputer (K132)**, including audio playback. The project owner has also accepted the rc-0.1.0.a image on K132. Use a FAT32 microSD card to keep recordings, notes, music, and settings. Prepare the card and check the existing application slot before installing. [Installation](INSTALLATION.md) · [Compatibility](COMPATIBILITY.md).
