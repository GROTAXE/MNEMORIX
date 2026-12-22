#pragma once

#include "BatteryMonitor.h"
#include "Clock.h"
#include "Network.h"

namespace mnx {

enum class WatchFace : uint8_t { DigitalNeon, AnalogClassic, CrtTerminal, Minimal, CyberDashboard, Count };
enum class WatchAccent : uint8_t { FaceDefault, Cyan, Green, Magenta, Amber, Blue, White, Custom, Count };
enum class WatchBackground : uint8_t { FaceDefault, Solid, Scanlines, Grid, Count };
enum class StartupDestination : uint8_t { Menu, Dashboard };
enum class WakeDestination : uint8_t { Previous, Dashboard, Menu };
enum class ClockAccuracy : uint8_t { Unknown, Estimated, Set, Network };
enum DashboardWidget : uint8_t { CountdownWidget = 1, WatchWidget = 2, AlarmWidget = 4, PendingWidget = 8 };
constexpr uint8_t AllDashboardWidgets = CountdownWidget | WatchWidget | AlarmWidget | PendingWidget;

struct DashboardSettings {
    StartupDestination startup = StartupDestination::Menu;
    WakeDestination wake = WakeDestination::Previous;
    WatchFace face = WatchFace::DigitalNeon;
    WatchAccent accent = WatchAccent::FaceDefault;
    WatchBackground background = WatchBackground::FaceDefault;
    uint32_t customRgb = 0x00e5cc;
    uint32_t timeout = 60, idleDelay = 30;
    uint8_t brightness = 85;
    uint8_t widgets = AllDashboardWidgets;
    bool seconds = false, date = true, weekday = true, analogReadout = true, blink = false, fade = true;
    bool battery = true, charging = true, network = true, sd = true, quick = true;
    bool alwaysOn = false, afterIdle = false, afterRecording = false;
};

struct DialPoint {
    int8_t x = 0, y = 0;
    bool operator==(const DialPoint& other) const { return x == other.x && y == other.y; }
};
struct DialHands {
    DialPoint hour, minute, second;
    bool operator==(const DialHands& other) const {
        return hour == other.hour && minute == other.minute && second == other.second;
    }
};

struct DashboardTime {
    char digits[10] = {}, meridiem[3] = {}, date[24] = {}, weekday[5] = {};
    DialHands hands;
    ClockAccuracy accuracy = ClockAccuracy::Unknown;
    bool operator==(const DashboardTime& other) const;
};

struct DashboardView {
    DashboardTime clock;
    BatteryIndicator battery;
    WifiState wifi = WifiState::Disabled;
    uint8_t wifiBars = 0, entrance = 0;
    bool trusted = false, card = false, quick = false, pending = false;
    uint64_t cardFree = 0;
    char countdown[13] = {}, stopwatch[13] = {}, alarm[17] = {};
};

enum DashboardChange : uint8_t { ClockChanged = 1, StatusChanged = 2, WidgetsChanged = 4, EntranceChanged = 8, FullDashboard = 15 };

// A wake event consumes one physical key gesture. Capture is evaluated first.
class WakeRelease {
public:
    void consume(uint64_t held) { waiting = held != 0; }
    bool permits(uint64_t held) {
        if (!held) waiting = false;
        return !waiting;
    }
private:
    bool waiting = false;
};

bool ordinaryWakeKey(uint64_t fresh);
DialPoint dialPoint(double turns, unsigned radius);
DialHands dialHands(const DateTime& date, bool seconds, uint16_t subsecondMs);
DashboardTime dashboardTime(const DateTime& date, ClockAccuracy accuracy, const ClockDisplay& clock,
    const DashboardSettings& prefs, uint16_t subsecondMs);
uint8_t dashboardChanges(const DashboardSettings& prefs, const DashboardView& before, const DashboardView& after);
uint32_t dashboardAccent(const DashboardSettings& prefs);
WatchBackground dashboardBackground(const DashboardSettings& prefs);
const char* watchFaceName(WatchFace face);
const char* watchAccentName(WatchAccent accent);
const char* watchBackgroundName(WatchBackground background);

}
