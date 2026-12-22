#include "BatteryMonitor.h"

#include <algorithm>
#include <cstdlib>

namespace mnx {
namespace {
constexpr int MinCellMv = 2850, MaxCellMv = 4350;
constexpr int CriticalMv = 3340, CriticalResetMv = 3450;
constexpr int LowMv = 3420, LowResetMv = 3480;
constexpr uint32_t SettleMs = 90000, TrendWindowMs = 30000;
constexpr uint32_t AnimationMs = 400;

bool plausible(int millivolts) { return millivolts >= MinCellMv && millivolts <= MaxCellMv; }

int estimatePercent(int millivolts) {
    // The pinned M5Unified conversion is equivalent to 3300–4100 mV.
    return std::max(0, std::min((millivolts - 3300) / 8, 100));
}
}

void BatteryMonitor::context(uint32_t now, uint8_t load, bool audioBusy, bool estimateEnabled) {
    if (load == loadSignature && audio == audioBusy && estimation == estimateEnabled) return;
    loadSignature = load;
    audio = audioBusy;
    estimation = estimateEnabled;
    resetTrend(now);
    updateState();
}

bool BatteryMonitor::sampleDue(uint32_t now, bool standby, bool diagnostics) const {
    // A suspect low or missing measurement needs a shorter confirmation interval.
    const uint32_t interval = diagnostics || criticalSamples == 1 || (invalid && invalid < 3) ? 2000
        : audio || view.critical ? 3500 : standby ? 10000 : 5000;
    return !attempted || now - lastAttempt >= interval;
}

void BatteryMonitor::updateVoltage(int millivolts) {
    recent[index] = millivolts;
    index = (index + 1) % 3;
    if (samples < 3) ++samples;
    const int median = samples < 3 ? millivolts : recent[0] + recent[1] + recent[2]
        - std::min({recent[0], recent[1], recent[2]}) - std::max({recent[0], recent[1], recent[2]});
    filteredEighths = filteredEighths ? (3 * filteredEighths + 8 * median + 2) / 4 : 8 * median;
    view.filteredMv = (filteredEighths + 4) / 8;
    const int percent = estimatePercent(view.filteredMv);
    if (view.percentage < 0 || std::abs(view.percentage - percent) >= 2 || percent == 0 || percent == 100)
        view.percentage = percent;
}

void BatteryMonitor::updateProtection(int millivolts) {
    if (view.charge == ChargeSignal::Charging || view.charge == ChargeSignal::Complete) {
        view.critical = low = false;
        criticalSamples = recoverySamples = 0;
        return;
    }
    if (!plausible(millivolts)) {
        criticalSamples = recoverySamples = 0;
        return;
    }
    if (millivolts <= CriticalMv) {
        if (criticalSamples < 2) ++criticalSamples;
        if (criticalSamples >= 2) view.critical = true;
    } else criticalSamples = 0;
    if (view.critical && millivolts >= CriticalResetMv) {
        if (++recoverySamples >= 2) view.critical = false;
    } else recoverySamples = 0;
    if (view.filteredMv <= LowMv) low = true;
    else if (view.filteredMv >= LowResetMv) low = false;
}

void BatteryMonitor::resetTrend(uint32_t now) {
    settledSince = now;
    trendWindow = view.estimatedCharging = false;
    risingWindows = 0;
}

void BatteryMonitor::updateTrend(int previousRaw, uint32_t now, uint32_t gap) {
    if (!estimation || audio || !plausible(view.rawMv) || view.rawMv < 3500 || view.rawMv > 4250
        || view.charge != ChargeSignal::Unknown || view.external == ExternalPower::Absent
        || gap > 15000 || (plausible(previousRaw) && std::abs(view.rawMv - previousRaw) > 45)) {
        resetTrend(now);
        return;
    }
    if (now - settledSince < SettleMs) return;
    if (!trendWindow) {
        trendSince = now;
        trendStartMv = trendPeakMv = view.filteredMv;
        trendWindow = true;
        return;
    }
    if (trendPeakMv - view.filteredMv >= 12) {
        resetTrend(now);
        return;
    }
    trendPeakMv = std::max(trendPeakMv, view.filteredMv);
    if (now - trendSince < TrendWindowMs) return;
    const int rise = view.filteredMv - trendStartMv;
    if (rise >= 12 && rise <= 45) {
        if (risingWindows < 3) ++risingWindows;
        view.estimatedCharging = risingWindows == 3;
    } else if (!view.estimatedCharging || rise < 5 || rise > 45) {
        resetTrend(now);
        return;
    }
    trendSince = now;
    trendStartMv = view.filteredMv;
}

void BatteryMonitor::sample(const BatteryReading& reading, uint32_t now) {
    const auto gap = attempted ? now - lastAttempt : 0;
    const int previousRaw = view.rawMv;
    const auto previousExternal = view.external;
    const auto previousCharge = view.charge;
    attempted = true;
    lastAttempt = now;
    view.rawMv = reading.millivolts;
    view.external = externalSignal.update(reading.external);
    view.charge = chargeSignal.update(reading.charge);
    if (previousExternal != view.external || previousCharge != view.charge) resetTrend(now);

    if (plausible(reading.millivolts)) {
        invalid = 0;
        view.measured = true;
        view.lastValidMs = now;
        updateVoltage(reading.millivolts);
    } else {
        if (invalid < 3) ++invalid;
        if (invalid == 3) {
            view.filteredMv = view.percentage = -1;
            filteredEighths = samples = index = 0;
            low = false;
        }
    }
    updateProtection(reading.millivolts);
    updateTrend(previousRaw, now, gap);
    updateState();
}

void BatteryMonitor::updateState() {
    if (view.charge == ChargeSignal::Complete) view.state = BatteryState::Full;
    else if (view.charge == ChargeSignal::Charging) view.state = BatteryState::Charging;
    else if (view.percentage >= 0 && view.critical) view.state = BatteryState::CriticalBattery;
    else if (view.percentage >= 0 && low) view.state = BatteryState::LowBattery;
    else if (view.estimatedCharging) view.state = BatteryState::ChargingEstimated;
    else if (view.external == ExternalPower::Present) view.state = BatteryState::ExternalPower;
    else if (view.external == ExternalPower::Absent && view.percentage >= 0) view.state = BatteryState::Discharging;
    else view.state = BatteryState::Unknown;
}

bool BatteryIndicator::operator==(const BatteryIndicator& other) const {
    return percentage == other.percentage && millivolts == other.millivolts
        && segments == other.segments && state == other.state && glyph == other.glyph;
}

BatteryIndicator batteryIndicator(const BatteryStatus& status, const BatterySettings& settings,
        bool allowAnimation, uint32_t now) {
    BatteryIndicator result;
    result.percentage = settings.percentage ? status.percentage : HiddenBatteryValue;
    result.millivolts = settings.voltage ? status.filteredMv : HiddenBatteryValue;
    result.state = status.state;
    const int measured = std::max(0, status.percentage);
    result.segments = measured ? 1 + measured * (BatterySegments - 1) / 100 : 0;
    result.glyph = status.percentage < 0 ? BatteryGlyph::Unknown : BatteryGlyph::Plain;
    if (settings.indicator) {
        switch (status.state) {
            case BatteryState::Charging: result.glyph = BatteryGlyph::Bolt; break;
            case BatteryState::ChargingEstimated: result.glyph = BatteryGlyph::EstimatedBolt; break;
            case BatteryState::ExternalPower: result.glyph = BatteryGlyph::Plug; break;
            case BatteryState::Full: result.glyph = BatteryGlyph::Full; break;
            case BatteryState::Unknown: result.glyph = BatteryGlyph::Unknown; break;
            default:
                if (status.external == ExternalPower::Present) result.glyph = BatteryGlyph::Plug;
                break;
        }
        if (allowAnimation && settings.animation && (result.glyph == BatteryGlyph::Bolt
            || result.glyph == BatteryGlyph::EstimatedBolt))
            result.segments = 1 + (now / AnimationMs) % BatterySegments;
    }
    return result;
}

const char* batteryStateName(BatteryState state) {
    switch (state) {
        case BatteryState::Discharging: return "Discharging";
        case BatteryState::ExternalPower: return "External power";
        case BatteryState::Charging: return "Charging";
        case BatteryState::ChargingEstimated: return "Charging (est.)";
        case BatteryState::Full: return "Full (confirmed)";
        case BatteryState::LowBattery: return "Low battery";
        case BatteryState::CriticalBattery: return "Critical battery";
        default: return "Unknown";
    }
}

const char* externalPowerName(ExternalPower power) {
    return power == ExternalPower::Present ? "Present" : power == ExternalPower::Absent ? "Absent" : "Unknown";
}

const char* batteryChargeName(const BatteryStatus& status) {
    switch (status.charge) {
        case ChargeSignal::Inactive: return "Inactive";
        case ChargeSignal::Charging: return "Charging";
        case ChargeSignal::Complete: return "Full (confirmed)";
        default: return status.estimatedCharging ? "Charging (est.)" : "Unknown";
    }
}

const char* batteryMethod(const BatteryStatus& status, const BatteryCapabilities& capabilities) {
    if (status.charge != ChargeSignal::Unknown) return "Hardware signal";
    if (status.estimatedCharging) return "ADC voltage trend";
    if (status.external != ExternalPower::Unknown) return "VBUS + ADC";
    return capabilities.voltage ? "ADC voltage only" : "Unavailable";
}

const char* batteryConfidence(const BatteryStatus& status) {
    if (status.charge != ChargeSignal::Unknown) return "Hardware";
    return status.estimatedCharging ? "Experimental" : "Unknown";
}

}
