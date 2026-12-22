#pragma once

#include <cstdint>

namespace mnx {

constexpr unsigned RgbSequenceCapacity = 5, RgbColorCapacity = 16, RgbPaletteSize = 10;
constexpr uint32_t MaxRgbRuntime = 900000, MaxAmbientRuntime = 300000;
constexpr uint32_t RgbFinalHoldMs = 1000;

enum class RgbProfile : uint8_t { Rainbow, Synthwave, Cyber, Crt, Fire, Ocean, Aurora, Breathing, Beacon, Custom, Count };
enum class RgbTransition : uint8_t { Instant, Linear, Smooth, Breathing };
enum class RgbDirection : uint8_t { Forward, Reverse, PingPong };
enum class RgbEnd : uint8_t { Restore, Off, Hold };
enum class RgbEvent : uint8_t { Startup, Wake, PowerSave, RecordPrepare, RecordSaved, ChargeStart, ChargeFull,
    NetworkUp, NetworkDown, WatchStart, WatchStop, Timer, Alarm, Count };
// Ordering is the single-pixel arbitration order, with the highest owner last.
enum class RgbOwner : uint8_t { Idle, Ambient, Preview, BootWake, Reactor, Stopwatch, LinkCharge, Alert, RecordEvent, Recording, Critical };

struct RgbSequence {
    uint32_t colors[RgbColorCapacity] = {0xff318c, 0xffffff, 0x00e5cc, 0xffbf40};
    uint8_t count = 4;
    bool insert(unsigned index, uint32_t rgb);
    bool erase(unsigned index);
    bool move(unsigned from, unsigned to);
};

struct RgbParams {
    uint32_t rgb = 0x00e5cc, maxMs = 12000;
    uint16_t stepMs = 250, transitionMs = 200, gapMs = 0, cycles = 3;
    uint8_t brightness = 30, sequence = 0;
    RgbTransition transition = RgbTransition::Smooth;
    RgbDirection direction = RgbDirection::Forward;
    RgbEnd end = RgbEnd::Restore;
    bool enabled = true, gamma = false;
};

struct RgbMapping {
    uint16_t stepMs = 250, cycles = 1, maxMs = 2000;
    uint8_t brightness = 30;
    RgbProfile profile = RgbProfile::Cyber;
    bool enabled = false;
};

struct RgbAmbientSettings {
    RgbProfile profile = RgbProfile::Breathing;
    uint32_t maxMs = 60000;
    uint16_t stepMs = 500;
    uint8_t brightness = 10;
    bool dashboard = false, stopOnActivity = true, resume = false;
};

struct RgbStudioSettings {
    RgbParams profiles[unsigned(RgbProfile::Count)];
    RgbSequence sequences[RgbSequenceCapacity];
    RgbMapping events[unsigned(RgbEvent::Count)];
    RgbAmbientSettings ambient;
    bool previewBoost = false, eventBoost = false;
    RgbStudioSettings();
};

struct RgbFrame {
    uint32_t rgb = 0;
    uint16_t loop = 0;
    uint8_t progress = 0;
    bool active = false;
};

uint32_t dimRgb(uint32_t rgb, unsigned gain);
constexpr uint32_t rgbToGrb(uint32_t rgb) { return ((rgb & 0x00ff00) << 8) | ((rgb & 0xff0000) >> 8) | (rgb & 255); }
uint32_t hsvRgb(uint16_t hue, uint8_t saturation, uint8_t value);
uint32_t blendRgb(uint32_t first, uint32_t second, unsigned position);
RgbSequence rgbProfileColors(RgbProfile profile, uint32_t base, const RgbSequence& custom);
const char* rgbProfileName(RgbProfile profile);
const char* rgbPaletteName(unsigned index);
uint32_t rgbPaletteColor(unsigned index);
const char* rgbEventName(RgbEvent event);
const char* rgbOwnerName(RgbOwner owner);

class RgbPlayback {
public:
    bool start(const RgbParams& params, const RgbSequence& colors, uint32_t now, bool infiniteAllowed);
    void stop() { running = paused = false; }
    void pause(uint32_t now);
    void resume(uint32_t now);
    bool isPaused() const { return paused; }
    RgbFrame frame(uint32_t now) const;
private:
    RgbParams options;
    RgbSequence sequence;
    uint32_t started = 0, cursorAt = 0, accumulated = 0;
    bool running = false, paused = false;
    unsigned colorIndex(unsigned step) const;
};

}
