#include "Dashboard.h"
#include "CaptureSettings.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace mnx {
namespace {
constexpr double TwoPi = 6.283185307179586;
constexpr uint32_t DefaultAccents[] = {0x00e5cc, 0xe5eff5, 0x67f58b, 0xffffff, 0x00e5cc};
constexpr uint32_t Accents[] = {0x00e5cc, 0x67f58b, 0xff318c, 0xffbf40, 0x468dff, 0xffffff};
}

bool ordinaryWakeKey(uint64_t fresh) { return (fresh & ~(keyBit(FnKey) | keyBit(ShiftKey))) != 0; }

DialPoint dialPoint(double turns, unsigned radius) {
    DialPoint point;
    point.x = std::lround(sin(turns * TwoPi) * radius);
    point.y = -std::lround(cos(turns * TwoPi) * radius);
    return point;
}

DialHands dialHands(const DateTime& date, bool seconds, uint16_t subsecondMs) {
    const double second = seconds ? date.second + subsecondMs / 1000.0 : 0;
    const double minute = date.minute + second / 60;
    const double hour = date.hour % 12 + minute / 60;
    return {dialPoint(hour / 12, 23), dialPoint(minute / 60, 33), seconds ? dialPoint(second / 60, 39) : DialPoint{}};
}

DashboardTime dashboardTime(const DateTime& date, ClockAccuracy accuracy, const ClockDisplay& clock,
        const DashboardSettings& prefs, uint16_t subsecondMs) {
    DashboardTime view;
    view.accuracy = accuracy;
    if (accuracy == ClockAccuracy::Unknown) {
        strcpy(view.digits, prefs.seconds ? "--:--:--" : "--:--");
        return view;
    }
    auto clockDate = date;
    if (clock.time == TimeFormat::TwelveHour) {
        strcpy(view.meridiem, date.hour < 12 ? "AM" : "PM");
        clockDate.hour = date.hour % 12 ? date.hour % 12 : 12;
    }
    formatClock(clockDate, prefs.seconds ? TimeFormat::Seconds : TimeFormat::Minutes, view.digits, sizeof(view.digits));
    if (prefs.blink && (date.second & 1))
        for (auto& ch : view.digits) if (ch == ':') ch = ' ';
    if (prefs.date) formatDate(date, clock.date, view.date, sizeof(view.date));
    if (prefs.weekday) snprintf(view.weekday, sizeof(view.weekday), "%s", weekdayName(weekday(date)));
    if (prefs.face == WatchFace::AnalogClassic) view.hands = dialHands(date, prefs.seconds, subsecondMs);
    return view;
}

bool DashboardTime::operator==(const DashboardTime& other) const {
    return accuracy == other.accuracy && hands == other.hands && !strcmp(digits, other.digits)
        && !strcmp(meridiem, other.meridiem) && !strcmp(date, other.date) && !strcmp(weekday, other.weekday);
}

uint8_t dashboardChanges(const DashboardSettings& prefs, const DashboardView& before, const DashboardView& after) {
    uint8_t changed = before.clock == after.clock ? 0 : ClockChanged;
    if ((prefs.battery && !(before.battery == after.battery))
        || (prefs.network && (before.wifi != after.wifi || before.wifiBars != after.wifiBars || before.trusted != after.trusted))
        || (prefs.sd && (before.card != after.card || before.cardFree != after.cardFree))
        || (prefs.quick && before.quick != after.quick)) changed |= StatusChanged;
    if (prefs.face == WatchFace::CyberDashboard
        && (before.pending != after.pending || strcmp(before.alarm, after.alarm)
        || strcmp(before.countdown, after.countdown) || strcmp(before.stopwatch, after.stopwatch))) changed |= WidgetsChanged;
    if (before.entrance != after.entrance) changed |= EntranceChanged;
    return changed;
}

uint32_t dashboardAccent(const DashboardSettings& prefs) {
    if (prefs.accent == WatchAccent::Custom) return prefs.customRgb;
    if (prefs.accent == WatchAccent::FaceDefault) return DefaultAccents[unsigned(prefs.face)];
    return Accents[unsigned(prefs.accent) - 1];
}

WatchBackground dashboardBackground(const DashboardSettings& prefs) {
    if (prefs.background != WatchBackground::FaceDefault) return prefs.background;
    if (prefs.face == WatchFace::DigitalNeon || prefs.face == WatchFace::CrtTerminal) return WatchBackground::Scanlines;
    if (prefs.face == WatchFace::CyberDashboard) return WatchBackground::Grid;
    return WatchBackground::Solid;
}

const char* watchFaceName(WatchFace face) {
    constexpr const char* names[] = {"Digital Neon", "Analog Classic", "CRT Terminal", "Minimal", "Cyber Dashboard"};
    return names[unsigned(face)];
}

const char* watchAccentName(WatchAccent accent) {
    constexpr const char* names[] = {"Face default", "Cyan", "Green", "Magenta", "Amber", "Blue", "White", "Custom RGB"};
    return names[unsigned(accent)];
}

const char* watchBackgroundName(WatchBackground background) {
    constexpr const char* names[] = {"Face default", "Solid", "Scanlines", "Grid"};
    return names[unsigned(background)];
}

}
