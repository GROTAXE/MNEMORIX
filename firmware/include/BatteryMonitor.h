#pragma once

#include <cstdint>

namespace mnx {

enum class ExternalPower : uint8_t { Unknown, Absent, Present };
enum class ChargeSignal : uint8_t { Unknown, Inactive, Charging, Complete };
enum class BatteryState : uint8_t {
    Unknown, Discharging, ExternalPower, Charging, ChargingEstimated, Full, LowBattery, CriticalBattery
};

struct BatterySettings {
    bool percentage = true;
    bool indicator = true;
    bool animation = true;
    bool voltage = false;
    bool warning = true;
    bool estimate = false;
};

struct BatteryCapabilities {
    bool voltage;
    bool externalPower;
    bool chargeStatus;
};

struct BatteryReading {
    int millivolts;
    ExternalPower external = ExternalPower::Unknown;
    ChargeSignal charge = ChargeSignal::Unknown;
    explicit BatteryReading(int mv = -1) : millivolts(mv) {}
};

struct BatteryStatus {
    int rawMv = -1, filteredMv = -1, percentage = -1;
    uint32_t lastValidMs = 0;
    bool measured = false, estimatedCharging = false, critical = false;
    ExternalPower external = ExternalPower::Unknown;
    ChargeSignal charge = ChargeSignal::Unknown;
    BatteryState state = BatteryState::Unknown;
};

enum class BatteryGlyph : uint8_t { Plain, Unknown, Plug, Bolt, EstimatedBolt, Full };

constexpr int HiddenBatteryValue = -2;

struct BatteryIndicator {
    int percentage = HiddenBatteryValue, millivolts = HiddenBatteryValue;
    uint8_t segments = 0;
    BatteryState state = BatteryState::Unknown;
    BatteryGlyph glyph = BatteryGlyph::Unknown;
    bool operator==(const BatteryIndicator& other) const;
};

constexpr int BatterySegments = 7;

class BatteryMonitor {
public:
    void context(uint32_t now, uint8_t load, bool audioBusy, bool estimateEnabled);
    bool sampleDue(uint32_t now, bool standby, bool diagnostics) const;
    void sample(const BatteryReading& reading, uint32_t now);
    const BatteryStatus& status() const { return view; }

private:
    template<typename Signal> struct DebouncedSignal {
        Signal previous = Signal::Unknown;
        Signal update(Signal value) {
            const Signal accepted = value == previous ? value : Signal::Unknown;
            previous = value;
            return accepted;
        }
    };

    BatteryStatus view;
    DebouncedSignal<ExternalPower> externalSignal;
    DebouncedSignal<ChargeSignal> chargeSignal;
    int16_t recent[3] = {};
    int filteredEighths = 0;
    uint8_t samples = 0, index = 0, invalid = 0;
    uint8_t criticalSamples = 0, recoverySamples = 0, risingWindows = 0;
    uint8_t loadSignature = 0;
    bool attempted = false, audio = false, estimation = false, low = false, trendWindow = false;
    uint32_t lastAttempt = 0, settledSince = 0, trendSince = 0;
    int trendStartMv = 0, trendPeakMv = 0;

    void updateVoltage(int millivolts);
    void updateProtection(int millivolts);
    void resetTrend(uint32_t now);
    void updateTrend(int previousRaw, uint32_t now, uint32_t gap);
    void updateState();
};

BatteryIndicator batteryIndicator(const BatteryStatus& status, const BatterySettings& settings,
    bool allowAnimation, uint32_t now);
const char* batteryStateName(BatteryState state);
const char* externalPowerName(ExternalPower power);
const char* batteryChargeName(const BatteryStatus& status);
const char* batteryMethod(const BatteryStatus& status, const BatteryCapabilities& capabilities);
const char* batteryConfidence(const BatteryStatus& status);

}
