#include "PowerManager.h"

namespace mnx {

void PowerManager::restore(PowerState previous, uint32_t now) {
    wake(now);
    if (!inhibited()) current = previous;
}

void PowerManager::tick(const PowerSettings& settings, uint32_t now, bool allowDisplayOff) {
    if (inhibited()) {
        if (!allowDisplayOff) lastUse = now;
        else if (settings.offSeconds && idleSeconds(now) >= settings.offSeconds)
            current = PowerState::DisplayOff;
        return;
    }
    if (current == PowerState::Standby || settings.profile == PowerProfile::Performance) return;
    const uint32_t idleSeconds = (now - lastUse) / 1000;
    if ((settings.autoStandby && settings.standbySeconds && idleSeconds >= settings.standbySeconds)
        || (settings.profile == PowerProfile::PowerSave && settings.offSeconds && idleSeconds >= settings.offSeconds)) {
        standby();
    } else if (settings.offSeconds && idleSeconds >= settings.offSeconds) {
        current = PowerState::DisplayOff;
    } else if (settings.autoDim && settings.dimSeconds && idleSeconds >= settings.dimSeconds && current == PowerState::Active) {
        current = PowerState::Dim;
    }
}

void PowerManager::tickDashboard(const PowerSettings& settings, uint32_t timeout, bool alwaysOn, bool critical, uint32_t now) {
    if (current == PowerState::Standby) return;
    if (critical) {
        // A dashboard should darken even while another owner has a short power lease.
        current = inhibited() ? PowerState::DisplayOff : PowerState::Standby;
        return;
    }
    if (inhibited()) { activity(now); return; }
    if (alwaysOn) return;
    const auto idle = idleSeconds(now);
    if (settings.autoStandby && settings.standbySeconds && idle >= settings.standbySeconds) standby();
    else if (timeout && idle >= timeout) current = settings.profile == PowerProfile::PowerSave
        ? PowerState::Standby : PowerState::DisplayOff;
}

WakeSource PowerManager::wakeSource() const {
    return current == PowerState::Standby ? WakeSource::PowerSave
        : current == PowerState::DisplayOff ? WakeSource::DisplayOff : WakeSource::Awake;
}

uint8_t PowerManager::brightness(uint8_t configured, uint8_t standby) const {
    if (current == PowerState::Standby) return standby;
    if (current == PowerState::DisplayOff) return 0;
    return current == PowerState::Dim ? configured / 4 : configured;
}

uint8_t PowerManager::recordingBrightness(const DisplaySettings& settings, CaptureMode mode,
    uint8_t normal, uint8_t previous, uint32_t elapsedMs) {
    if (mode == CaptureMode::Manual) {
        return settings.keepManualOn || !settings.recordSeconds || elapsedMs / 1000 < settings.recordSeconds ? normal : 0;
    }
    const auto display = mode == CaptureMode::Hold ? settings.hold : settings.toggle;
    if (display == DisplayMode::LedOnly) return 0;
    if (display == DisplayMode::KeepState || (!previous && !settings.wakeOnCapture)) return previous;
    if (display == DisplayMode::Timed && settings.quickSeconds && elapsedMs / 1000 >= settings.quickSeconds) return 0;
    return normal;
}

void PowerManager::backlightSet(uint8_t actual, uint32_t now) {
    fadeFrom = fadeTarget = actual;
    fadeStarted = now;
}

uint8_t PowerManager::fadeTo(uint8_t target, uint32_t now, bool enabled) {
    if (!enabled) {
        backlightSet(target, now);
        return target;
    }
    constexpr uint32_t TransitionMs = 180;
    const auto levelAt = [&](uint32_t elapsed) -> uint8_t {
        if (elapsed >= TransitionMs) return fadeTarget;
        return fadeFrom + (int(fadeTarget) - fadeFrom) * int(elapsed) / int(TransitionMs);
    };
    const auto level = levelAt(now - fadeStarted);
    if (target != fadeTarget) {
        fadeFrom = level;
        fadeTarget = target;
        fadeStarted = now;
    }
    return level;
}

bool PowerManager::wantsIdleClock(const PowerSettings& settings) const {
    return settings.idleClock && current == PowerState::Standby && !inhibited();
}

uint8_t PowerManager::batteryLoadSignature(uint8_t backlight, bool idleCpu, bool rgb) const {
    const uint8_t level = !backlight ? 0 : backlight == 255 ? 9 : 1 + backlight / 32;
    return level | (dark() ? 0x10 : 0) | (idleCpu ? 0x20 : 0) | (rgb ? 0x40 : 0);
}

}
