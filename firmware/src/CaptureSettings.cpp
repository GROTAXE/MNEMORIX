#include "CaptureSettings.h"
#include <cctype>
#include <cstdio>
#include <cstring>

namespace mnx {

Quality CaptureSettings::quality(CaptureMode mode) const {
    const Quality selected = mode == CaptureMode::Hold ? hold : mode == CaptureMode::Toggle ? toggle : manual;
    return selected == Quality::Global ? global : selected;
}

uint32_t CaptureSettings::limit(CaptureMode mode) const {
    return mode == CaptureMode::Hold ? holdLimit : mode == CaptureMode::Toggle ? toggleLimit : 0;
}

namespace {
constexpr char KeyCharacters[] =
    "`1234567890-=\x01"
    "\x02" "qwertyuiop[]\\"
    "\x03\x04" "asdfghjkl;'\x05"
    "\x06\x07\x08" "zxcvbnm,./ ";
static_assert(sizeof(KeyCharacters) == 57, "Cardputer matrix has 56 positions");
}

uint8_t physicalKey(char unshifted) {
    for (uint8_t id = 0; id < 56; ++id) if (KeyCharacters[id] == unshifted) return id;
    return NoKey;
}

char keyCharacter(uint8_t key) { return key < 56 ? KeyCharacters[key] : 0; }

void hotkeyName(Hotkey key, char* text, unsigned size) {
    if (key.id == BtnG0) { snprintf(text, size, "BtnG0"); return; }
    static const char* const special[] = {"", "DEL", "TAB", "FN", "SHIFT", "ENTER", "CTRL", "OPT", "ALT"};
    const char c = keyCharacter(key.id);
    const char* prefix = key.withFn ? "FN + " : "";
    if (!c) snprintf(text, size, "--");
    else if (c < 9) snprintf(text, size, "%s%s", prefix, special[unsigned(c)]);
    else if (c == ' ') snprintf(text, size, "%sSPACE", prefix);
    else snprintf(text, size, "%s%c", prefix, toupper(static_cast<unsigned char>(c)));
}

bool shortcutConflict(Hotkey key) {
    const char c = keyCharacter(key.id);
    if (!c) return false;
    return key.withFn ? strchr("`,./;", c) != nullptr : strchr("`,./;rlspicx[]-+=q awdjk", c) != nullptr;
}

bool hotkeysCompatible(Hotkey first, Hotkey second) {
    return first.id != second.id && !(first.id == FnKey && second.withFn) && !(second.id == FnKey && first.withFn);
}

Hotkey CaptureSettings::binding(CaptureMode mode) const {
    if (mode == CaptureMode::Hold) return g0Mode == G0Mode::Hold ? Hotkey(BtnG0) : holdKey;
    if (mode == CaptureMode::Toggle) return g0Mode == G0Mode::Toggle ? Hotkey(BtnG0) : toggleKey;
    return {};
}

uint16_t CaptureSettings::threshold(CaptureMode mode) const {
    const uint16_t normal = mode == CaptureMode::Hold ? holdMs : 0;
    if (!protection || binding(mode).id != BtnG0) return normal;
    const uint16_t minimum = mode == CaptureMode::Hold ? 150 : 80;
    return normal < minimum ? minimum : normal;
}

bool CaptureSettings::assign(CaptureMode mode, Hotkey key) {
    if (key.id == BtnG0) {
        if (key.withFn || mode == CaptureMode::Manual) return false;
        const auto other = mode == CaptureMode::Hold ? CaptureMode::Toggle : CaptureMode::Hold;
        if (binding(other).id == BtnG0) return false;
        g0Mode = mode == CaptureMode::Hold ? G0Mode::Hold : G0Mode::Toggle;
        return true;
    }
    if (!assignableKey(key.id) || (key.withFn && key.id == FnKey) || mode == CaptureMode::Manual) return false;
    auto& target = mode == CaptureMode::Hold ? holdKey : toggleKey;
    const auto other = mode == CaptureMode::Hold ? toggleKey : holdKey;
    if (!hotkeysCompatible(key, other)) return false;
    if (binding(mode).id == BtnG0) g0Mode = G0Mode::Disabled;
    target = key;
    return true;
}

bool CaptureSettings::claims(uint8_t key) const {
    const auto h = binding(CaptureMode::Hold), t = binding(CaptureMode::Toggle);
    return enabled && ((holdEnabled && !h.withFn && h.id == key)
        || (toggleEnabled && !t.withFn && t.id == key));
}

const char* qualityName(Quality quality) {
    constexpr const char* names[] = {"GLOBAL", "LOW", "NORMAL", "HIGH"};
    return names[static_cast<unsigned>(quality)];
}

const char* powerName(PowerProfile profile) {
    constexpr const char* names[] = {"Performance", "Balanced", "Power Save", "Light Sleep", "Deep Sleep"};
    return names[static_cast<unsigned>(profile)];
}

const char* modeName(CaptureMode mode) {
    constexpr const char* names[] = {"manual", "hold_to_record", "toggle_to_record"};
    return names[static_cast<unsigned>(mode)];
}

const char* stopName(StopReason reason) {
    constexpr const char* names[] = {"unknown", "manual_stop", "key_release", "toggle_stop", "duration_limit",
        "storage_full", "low_battery", "audio_error", "recovered", "storage_error", "wav_size_limit"};
    return names[static_cast<unsigned>(reason)];
}

const char* wakeName(WakeSource wake) {
    constexpr const char* names[] = {"awake", "display_off", "power_save"};
    return names[static_cast<unsigned>(wake)];
}

}
