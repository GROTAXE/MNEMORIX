#include "QuickCapture.h"
#include "Wav.h"

namespace mnx {

void HardwareButton::sample(bool level, bool ready, uint32_t now, uint16_t debounce) {
    pressed = released = false;
    if (!ready) {
        armed = waiting = stable = down = false;
        return;
    }
    if (!waiting || level != down) {
        waiting = true;
        changed = now;
        down = level;
    }
    if (!armed) {
        // Also cover the pinned SDK's initial 10 ms debounce window.
        if (!down && now - changed >= debounce + 10u) armed = true;
        return;
    }
    if (down == stable || now - changed < debounce) return;
    stable = down;
    if (stable) {
        pressed = true;
        ++presses;
        pressedAt = changed;
    } else {
        released = true;
        ++releases;
        lastHold = changed - pressedAt;
    }
}

bool QuickCapture::Button::update(bool chord, bool keyReleased, uint32_t now, uint16_t debounce) {
    if (rawReleased && !raw && now - releasedAt >= debounce) {
        consumed = false;
        if (chord) stable = false;
    }
    if (raw != chord) {
        raw = chord;
        changed = now;
    }
    if (keyReleased != rawReleased) {
        rawReleased = keyReleased;
        releasedAt = now;
    }
    if (stable == raw || now - changed < debounce) return false;
    stable = raw;
    if (stable) downAt = now;
    return true;
}

QuickAction QuickCapture::tick(const PhysicalKeys& keys, const CaptureSettings& settings, uint32_t now,
    bool allowStart, bool standby) {
    const bool taking = phase == CapturePhase::Waking || phase == CapturePhase::Prepare
        || phase == CapturePhase::RecordingHold || phase == CapturePhase::RecordingToggle;
    const auto h = settings.binding(CaptureMode::Hold);
    const auto t = settings.binding(CaptureMode::Toggle);
    const bool holdDown = taking && mode == CaptureMode::Hold
        ? keys.holding(h) : keys.matches(h);
    hold.update(holdDown, !keys.down(h.id), now, settings.debounceMs);
    toggle.update(keys.matches(t), !keys.down(t.id), now, settings.debounceMs);
    const bool toggleReady = toggle.raw && toggle.stable && !toggle.consumed
        && now - toggle.downAt >= settings.threshold(CaptureMode::Toggle);
    if (taking && mode == CaptureMode::Hold && !hold.stable) return QuickAction::Release;
    if (taking && mode == CaptureMode::Toggle && toggleReady) {
        toggle.consumed = true;
        return QuickAction::StopToggle;
    }
    if (!allowStart || !settings.enabled) {
        if (hold.raw || keys.down(h.id)) hold.consumed = true;
        if (!(taking && mode == CaptureMode::Toggle) && (toggle.raw || keys.down(t.id)))
            toggle.consumed = true;
        return QuickAction::None;
    }
    idle(standby);
    if (settings.holdEnabled && hold.raw && hold.stable && !hold.consumed && now - hold.downAt >= settings.threshold(CaptureMode::Hold)) {
        hold.consumed = true;
        return QuickAction::StartHold;
    }
    if (settings.toggleEnabled && toggleReady) {
        toggle.consumed = true;
        return QuickAction::StartToggle;
    }
    return QuickAction::None;
}

void QuickCapture::active() {
    phase = mode == CaptureMode::Hold ? CapturePhase::RecordingHold
        : mode == CaptureMode::Toggle ? CapturePhase::RecordingToggle : CapturePhase::RecordingManual;
}

bool durationReached(uint64_t startUs, uint64_t nowUs, uint32_t seconds) {
    return seconds && nowUs - startUs >= uint64_t(seconds) * 1000000;
}

uint32_t captureBytesAtStop(uint64_t startUs, uint64_t stopUs, uint32_t sampleRate) {
    if (!startUs || stopUs <= startUs || !sampleRate) return 0;
    const auto elapsed = stopUs - startUs;
    if (elapsed / 1000000 >= uint64_t(MaxPcmBytes) / (sampleRate * 2) + 1) return MaxPcmBytes;
    const auto bytes = (elapsed * sampleRate / 1000000) * 2;
    return bytes > MaxPcmBytes ? MaxPcmBytes : uint32_t(bytes);
}

}
