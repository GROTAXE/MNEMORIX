#pragma once

#include "CaptureSettings.h"

namespace mnx {

struct PhysicalKeys {
    uint64_t held = 0, fresh = 0;
    bool down(uint8_t id) const { return (held & keyBit(id)) != 0; }
    bool pressed() const { return held != 0; }
    bool matches(Hotkey key) const { return key.mask() && held == key.mask(); }
    bool holding(Hotkey key) const { return key.mask() && (held & key.mask()) == key.mask(); }
};

// All times are unsigned millis() differences. Only a stable, post-init
// release arms G0. Diagnostics use the same sampled level as the recorder.
struct HardwareButton {
    bool armed = false, down = false, stable = false;
    bool pressed = false, released = false, waiting = false;
    uint32_t changed = 0, pressedAt = 0, lastHold = 0;
    uint32_t presses = 0, releases = 0;
    void sample(bool level, bool ready, uint32_t now, uint16_t debounce);
};

enum class QuickAction { None, StartHold, StartToggle, Release, StopToggle };
enum class CapturePhase { Idle, Standby, Waking, Prepare, RecordingHold, RecordingToggle,
    RecordingManual, StopRequested, Finalizing, Saved, ReturnToStandby, Error };

class QuickCapture {
public:
    QuickAction tick(const PhysicalKeys& keys, const CaptureSettings& settings, uint32_t now,
        bool allowStart, bool standby);
    void begin(CaptureMode next) { mode = next; phase = CapturePhase::Waking; }
    void advance(CapturePhase next) { phase = next; }
    void active();
    void idle(bool standby) { phase = standby ? CapturePhase::Standby : CapturePhase::Idle; }
    CaptureMode currentMode() const { return mode; }
    CapturePhase state() const { return phase; }

private:
    struct Button {
        uint32_t changed = 0, downAt = 0, releasedAt = 0;
        bool raw = false, stable = false, consumed = true, rawReleased = false;
        bool update(bool chord, bool keyReleased, uint32_t now, uint16_t debounce);
    };
    Button hold, toggle;
    CapturePhase phase = CapturePhase::Idle;
    CaptureMode mode = CaptureMode::Manual;
};

bool durationReached(uint64_t startUs, uint64_t nowUs, uint32_t seconds);
uint32_t captureBytesAtStop(uint64_t startUs, uint64_t stopUs, uint32_t sampleRate);

}
