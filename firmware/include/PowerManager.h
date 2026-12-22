#pragma once

#include "CaptureSettings.h"
#include "FeedbackSettings.h"

namespace mnx {

enum class PowerState { Active, Dim, DisplayOff, Standby };
enum class PowerOwner : uint8_t { Capture = 1, Playback = 2, Recovery = 4, Storage = 8, Boot = 16, Feedback = 32, Bluetooth = 64 };

class PowerManager {
public:
    class Lease {
    public:
        Lease(PowerManager& manager, PowerOwner owner) : power(manager), held(owner) { power.acquire(owner); }
        ~Lease() { power.release(held); }
        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;
    private:
        PowerManager& power;
        PowerOwner held;
    };

    void begin(uint32_t now) { wake(now); }
    void acquire(PowerOwner owner) { owners |= static_cast<uint8_t>(owner); }
    void release(PowerOwner owner) { owners &= ~static_cast<uint8_t>(owner); }
    bool inhibited() const { return owners != 0; }
    void wake(uint32_t now) { lastUse = now; current = PowerState::Active; }
    void activity(uint32_t now) { lastUse = now; }
    void standby() { if (!inhibited()) current = PowerState::Standby; }
    void restore(PowerState previous, uint32_t now);
    void tick(const PowerSettings& settings, uint32_t now, bool allowDisplayOff = false);
    void tickDashboard(const PowerSettings& settings, uint32_t timeout, bool alwaysOn, bool critical, uint32_t now);
    uint32_t idleSeconds(uint32_t now) const { return (now - lastUse) / 1000; }
    PowerState state() const { return current; }
    bool dark() const { return current == PowerState::DisplayOff || current == PowerState::Standby; }
    WakeSource wakeSource() const;
    uint8_t brightness(uint8_t configured, uint8_t standby = 0) const;
    static uint8_t recordingBrightness(const DisplaySettings& settings, CaptureMode mode,
        uint8_t normal, uint8_t previous, uint32_t elapsedMs);
    uint8_t fadeTo(uint8_t target, uint32_t now, bool enabled);
    void backlightSet(uint8_t actual, uint32_t now);
    bool wantsIdleClock(const PowerSettings& settings) const;
    uint8_t batteryLoadSignature(uint8_t backlight, bool idleCpu, bool rgb) const;

private:
    PowerState current = PowerState::Active;
    uint32_t lastUse = 0;
    uint8_t owners = 0;
    uint8_t fadeFrom = 0, fadeTarget = 0;
    uint32_t fadeStarted = 0;
};

}
