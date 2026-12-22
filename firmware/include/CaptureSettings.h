#pragma once

#include <cstdint>

namespace mnx {

enum class PowerProfile : uint8_t { Performance, Balanced, PowerSave, LightSleep, DeepSleep };
enum class Quality : uint8_t { Global, Low, Normal, High };
enum class G0Mode : uint8_t { Hold, Toggle, Wake, Disabled };
enum class CaptureMode : uint8_t { Manual, Hold, Toggle };
enum class StopReason : uint8_t { None, Manual, Release, Toggle, Limit, StorageFull, LowBattery, AudioError, Recovered, StorageError, FormatLimit };
enum class WakeSource : uint8_t { Awake, DisplayOff, PowerSave };

struct PowerSettings {
    PowerProfile profile = PowerProfile::Balanced;
    bool autoStandby = true;
    uint32_t dimSeconds = 15, offSeconds = 60, standbySeconds = 300;
    bool anyKeyWakes = true, captureWakes = true, returnToStandby = false;
    bool idleClock = false, lowBattery = true, autoDim = true;
};

constexpr uint8_t NoKey = 255, FnKey = 28, ShiftKey = 29, DelKey = 13, EnterKey = 41, TabKey = 14;
// Separate from the 4 x 14 matrix. Never index the keyboard table with this ID.
constexpr uint8_t BtnG0 = 56;
constexpr uint8_t DefaultHoldKey = 18, DefaultToggleKey = 19;
constexpr bool assignableKey(uint8_t key) { return key < 56 && key != DelKey && key != EnterKey; }
constexpr uint64_t keyBit(uint8_t key) { return key <= BtnG0 ? uint64_t(1) << key : 0; }

struct Hotkey {
    uint8_t id;
    bool withFn;
    constexpr Hotkey(uint8_t physical = NoKey, bool legacy = false) : id(physical), withFn(legacy) {}
    uint64_t mask() const { return keyBit(id) | (withFn ? keyBit(FnKey) : 0); }
};

uint8_t physicalKey(char unshifted);
char keyCharacter(uint8_t key);
void hotkeyName(Hotkey key, char* text, unsigned size);
bool shortcutConflict(Hotkey key);
bool hotkeysCompatible(Hotkey first, Hotkey second);

struct CaptureSettings {
    bool enabled = true, holdEnabled = true, toggleEnabled = true;
    G0Mode g0Mode = G0Mode::Hold;
    bool protection = true;
    // Retain both keyboard bindings when G0 takes over a role.
    Hotkey holdKey{DefaultHoldKey}, toggleKey{DefaultToggleKey};
    uint16_t debounceMs = 25, holdMs = 150;
    uint32_t holdLimit = 120, toggleLimit = 600;
    bool returnToStandby = false, led = true;
    Quality global = Quality::Normal, manual = Quality::Global, hold = Quality::Global, toggle = Quality::Global;

    Quality quality(CaptureMode mode) const;
    uint32_t limit(CaptureMode mode) const;
    Hotkey binding(CaptureMode mode) const;
    uint16_t threshold(CaptureMode mode) const;
    bool assign(CaptureMode mode, Hotkey key);
    bool claims(uint8_t key) const;
};

struct CaptureInfo {
    CaptureMode mode = CaptureMode::Manual;
    StopReason reason = StopReason::None;
    WakeSource wake = WakeSource::Awake;
    PowerProfile power = PowerProfile::Balanced;
    uint32_t limit = 0;
    bool led = false;
    char trigger[16] = {};
};

constexpr uint32_t MaxCustomSeconds = 86400;
constexpr uint32_t sampleRate(Quality quality) {
    return quality == Quality::Low ? 8000 : quality == Quality::High ? 24000 : 16000;
}

const char* qualityName(Quality quality);
const char* powerName(PowerProfile profile);
const char* modeName(CaptureMode mode);
const char* stopName(StopReason reason);
const char* wakeName(WakeSource wake);


}
