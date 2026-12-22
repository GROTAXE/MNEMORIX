#pragma once

#include <cstdint>

namespace mnx {

enum class SoundProfile : uint8_t { Classic, Digital, Retro, Soft };
enum class DisplayMode : uint8_t { AlwaysOn, Timed, KeepState, LedOnly };
enum class LedPattern : uint8_t { Solid, Single, Double, Triple, Slow, Fast, Pulse, FadeIn, FadeOut, Off };
enum class LedEvent : uint8_t { Start, Active, Saved };

struct RecordingSoundSettings {
    bool start = true, stop = true;
    SoundProfile startProfile = SoundProfile::Classic, stopProfile = SoundProfile::Classic;
    uint8_t volume = 102;
};

struct DisplaySettings {
    DisplayMode hold = DisplayMode::AlwaysOn, toggle = DisplayMode::AlwaysOn;
    bool wakeOnCapture = true, keepManualOn = true, waveform = true, animation = true, fade = true;
    uint8_t standbyBrightness = 0;
    uint32_t quickSeconds = 10, recordSeconds = 10, savedMs = 2000;
};

struct LedEventSettings {
    bool enabled;
    LedPattern pattern;
    uint8_t palette, brightness;
    uint32_t custom, durationMs, intervalMs;
    uint8_t flashes;
};

struct LedSettings {
    bool standby = false, error = true;
    uint8_t ambientBrightness = 64;
    LedEventSettings start{true, LedPattern::Double, 1, 64, 0x00e5cc, 250, 110, 3};
    LedEventSettings active{true, LedPattern::Solid, 0, 64, 0xff394f, 500, 300, 3};
    LedEventSettings saved{true, LedPattern::Solid, 3, 64, 0x67f58b, 500, 250, 3};

    LedEventSettings& event(LedEvent id);
    const LedEventSettings& event(LedEvent id) const;
};

constexpr uint8_t MinLcdBrightness = 26;
constexpr uint32_t MaxFeedbackMs = 10000;
const char* displayModeName(DisplayMode mode);
const char* ledColorName(uint8_t palette);
const char* ledPatternName(LedPattern pattern);
const char* ledEventName(LedEvent event);
uint32_t ledColor(const LedEventSettings& event);

}
