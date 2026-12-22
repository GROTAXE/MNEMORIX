#pragma once

#include "Storage.h"
#include "MainMenu.h"
#include "Notes.h"
#include "Metronome.h"
#include "AudioReactor.h"
#include "Clock.h"
#include "PhoneTime.h"
#include "TimeControl.h"
#include "BatteryMonitor.h"
#include "FeedbackSettings.h"
#include "Dashboard.h"
#include "RgbAnimation.h"
#include "Mmx.h"

namespace mnx {

class Config {
public:
    static constexpr uint8_t DefaultBrightness = 134;
    uint8_t brightness = DefaultBrightness;
    uint8_t volume = 85;
    bool startupSound = true;
    bool uiSound = true;
    bool animation = true;
    char name[TextMax + 1] = "MNEMORIX";
    PowerSettings power;
    CaptureSettings capture;
    LedSettings led;
    RecordingSoundSettings recordingSound;
    DisplaySettings display;
    ClockDisplay clockDisplay;
    BatterySettings battery;
    TimeSettings time;
    DashboardSettings dashboard;
    menu::Layout menuLayout;
    reactor::Settings reactorPrefs;
    notes::Prefs notePrefs;
    metro::Book metronome;
    bool fullUsb = false;
    RgbStudioSettings rgbStudio;
    MmxSettings mmx;
    struct ClockCheckpoint {
        ClockDisplay display;
        uint64_t anchor;
        int64_t anchorTicks, tlsAnchor, tlsAnchorTicks;
        int minutesEast;
        phone::Source source;
    };
    ClockCheckpoint clockCheckpoint() const;
    void restoreClock(const ClockCheckpoint& checkpoint);
    void reset();
    void load();
    bool save() const;
    bool setClock(const DateTime& date);
    bool setClock(const char* date);
    bool setNetworkClock(int64_t utc);
    int64_t tlsTime() const;
    phone::Source clockSource() const {
        return !clockKnown() ? phone::Source::None : source == phone::Source::None ? phone::Source::Estimate : source;
    }
    bool setSample(int64_t utc, int offset, phone::Source origin);
    bool networkClock() const { return clockSource() == phone::Source::Ntp; }
    DateTime dateTime() const;
    ClockAccuracy dashboardClock(DateTime& date, uint16_t& subsecond) const;
    WallTime wallTime() const;
    bool clockKnown() const;
    bool clockEstimated() const { return clockSource() == phone::Source::Estimate; }
    bool migrationPending() const { return migrating; }
    void statusClock(char* output, size_t size) const;
    ClockStamp stamp() const;
    void clockText(char* output, size_t size) const;

private:
    uint64_t anchor = 0;
    int64_t anchorTicks = 0;
    int minutesEast = 0;
    phone::Source source = phone::Source::None;
    int64_t tlsAnchor = 0, tlsAnchorTicks = 0;
    mutable bool migrating = false;
    uint64_t now() const;
};

}
