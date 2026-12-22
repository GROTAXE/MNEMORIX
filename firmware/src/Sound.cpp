#include "Sound.h"
#ifndef MNX_HOST
#include "Hal.h"
#endif

namespace mnx {
namespace {

constexpr uint16_t ClassicStart[] = {740, 56, 0, 10, 1120, 68, 0, 0};
constexpr uint16_t ClassicStop[] = {1120, 54, 0, 10, 690, 76, 0, 0};
constexpr uint16_t DigitalStart[] = {1060, 34, 1380, 36, 1850, 46, 0, 0};
constexpr uint16_t DigitalStop[] = {1750, 32, 1320, 38, 910, 52, 0, 0};
constexpr uint16_t RetroStart[] = {392, 35, 587, 35, 784, 40, 1175, 65, 0, 0};
constexpr uint16_t RetroStop[] = {988, 38, 784, 38, 523, 45, 349, 61, 0, 0};
constexpr uint16_t SoftStart[] = {440, 42, 0, 12, 585, 46, 0, 0};
constexpr uint16_t SoftStop[] = {585, 40, 0, 12, 392, 52, 0, 0};

constexpr uint16_t AlarmTone[] = {880, 130, 0, 60, 880, 140, 0, 60, 1320, 180, 0, 0};
constexpr uint16_t CyberTone[] = {1270, 46, 1510, 50, 1830, 75, 0, 90, 970, 130, 0, 0};
constexpr uint16_t BellTone[] = {1245, 85, 1661, 180, 0, 55, 932, 220, 0, 0};
constexpr uint16_t ArcadeTone[] = {523, 75, 698, 65, 784, 65, 1047, 85, 1319, 170, 0, 0};

#ifndef MNX_HOST
constexpr uint16_t Startup[] = {330,110, 494,110, 659,120, 0,35, 554,130, 740,130,
    988,160, 0,45, 880,115, 740,110, 554,110, 659,125, 988,170, 1319,260, 0,0};
constexpr uint16_t Navigate[] = {880,25, 0,0};
constexpr uint16_t Completed[] = {784,70, 659,110, 0,0};
constexpr uint16_t Confirm[] = {988,70, 0,0};
constexpr uint16_t Error[] = {262,90, 196,140, 0,0};
constexpr uint16_t LowBattery[] = {392,90, 0,70, 330,110, 0,0};
constexpr uint8_t Wave[] = {86, 185, 185, 168, 117, 86, 74, 86};
constexpr int Channel = 1;
#endif

}

const char* soundProfileName(SoundProfile profile) {
    constexpr const char* names[] = {"Roger Classic", "Digital Comms", "Retro Chip", "Soft Pulse"};
    return names[static_cast<unsigned>(profile)];
}

const uint16_t* feedbackTones(SoundProfile profile, FeedbackCue cue) {
    constexpr const uint16_t* tones[][2] = {{ClassicStart, ClassicStop}, {DigitalStart, DigitalStop},
        {RetroStart, RetroStop}, {SoftStart, SoftStop}};
    return tones[static_cast<unsigned>(profile)][cue == FeedbackCue::Stop];
}

const char* timeSoundName(TimeSound profile) {
    constexpr const char* names[] = {"Roger Classic", "Digital Comms", "Retro Chip", "Soft Pulse",
        "Retro Alarm", "Cyber Alert", "Digital Bell", "Arcade Wake"};
    return unsigned(profile) < 8 ? names[unsigned(profile)] : names[4];
}

const uint16_t* timeSoundTones(TimeSound profile) {
    constexpr const uint16_t* tones[] = {ClassicStart, DigitalStart, RetroStart, SoftStart,
        AlarmTone, CyberTone, BellTone, ArcadeTone};
    return unsigned(profile) < 8 ? tones[unsigned(profile)] : AlarmTone;
}

uint16_t feedbackDuration(SoundProfile profile, FeedbackCue cue) {
    uint16_t milliseconds = 0;
    for (auto steps = feedbackTones(profile, cue); steps[1]; steps += 2) milliseconds += steps[1];
    return milliseconds;
}

#ifndef MNX_HOST
void Sound::play(Cue cue) {
    if (active() && cue == Cue::Navigate) return;
    cancel();
    switch (cue) {
        case Cue::Startup: start(Startup); break;
        case Cue::Navigate: start(Navigate); break;
        case Cue::Completed: start(Completed); break;
        case Cue::Confirm: start(Confirm); break;
        case Cue::Error: start(Error); break;
        case Cue::LowBattery: start(LowBattery); break;
    }
}

void Sound::feedback(SoundProfile profile, FeedbackCue cue, uint8_t volume) {
    startFeedback(feedbackTones(profile, cue), profile == SoundProfile::Soft && volume ? volume / 2 + 1 : volume);
}

void Sound::notification(TimeSound profile, uint8_t volume, bool fade) {
    startFeedback(timeSoundTones(profile), fade && volume ? (volume + 3) / 4 : volume);
    timeCue = active();
    if (timeCue && fade) {
        fadeVolume = volume;
        fadeStarted = fadeUpdated = millis();
    }
}

void Sound::startFeedback(const uint16_t* sequence, uint8_t volume) {
    cancel();
    if (!volume) return;
    auto& speaker = M5Cardputer.Speaker;
    previousVolume = speaker.getVolume();
    overrideVolume = true;
    speaker.setVolume(volume);
    const auto config = speaker.config();
    // isPlaying covers queued wave data. Allow the I2S DMA queue to drain before changing audio direction.
    drainMs = (1000u * config.dma_buf_len * config.dma_buf_count + config.sample_rate - 1) / config.sample_rate + 8;
    start(sequence);
    if (!active()) finish();
}

void Sound::start(const uint16_t* sequence) {
    if (!M5Cardputer.Speaker.begin()) return;
    steps = sequence;
    next = millis();
    tick();
}

void Sound::tick() {
    const auto now = millis();
    if (fadeVolume && now - fadeUpdated >= 30) {
        const auto elapsed = now - fadeStarted;
        const auto part = elapsed < 350 ? 350 + 3 * elapsed : 1400;
        M5Cardputer.Speaker.setVolume(fadeVolume * part / 1400);
        fadeUpdated = now;
        if (elapsed >= 350) fadeVolume = 0;
    }
    if (!active() || int32_t(now - next) < 0) return;
    const auto duration = steps[1];
    if (!duration) {
        if (M5Cardputer.Speaker.isPlaying(Channel)) return;
        if (drainMs && !draining) {
            draining = true;
            next = now + drainMs;
        } else finish();
        return;
    }
    if (steps[0]) M5Cardputer.Speaker.tone(steps[0], duration, Channel, true, Wave, sizeof(Wave));
    steps += 2;
    next = now + duration;
}

void Sound::finish() {
    if (overrideVolume) M5Cardputer.Speaker.setVolume(previousVolume);
    overrideVolume = draining = timeCue = false;
    drainMs = fadeVolume = 0;
    steps = nullptr;
}

void Sound::cancel() {
    if (active()) M5Cardputer.Speaker.stop(Channel);
    finish();
}
#endif

}
