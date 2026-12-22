#pragma once

#include "Clock.h"
#include "FeedbackSettings.h"

namespace mnx {

constexpr unsigned AlarmCapacity = 10, LapCapacity = 24, AlarmNameBytes = 17;
constexpr uint32_t MaxCountdownSeconds = 359999;
enum class TimerState : uint8_t { Ready, Running, Paused, Stopped, Done };
enum class TimePrecision : uint8_t { Minutes, Centiseconds, Hours, HoursCentiseconds };
enum class LapEvent : uint8_t { Start, Stop, Resume, Lap, Reset, Count };
enum class AlarmRepeat : uint8_t { Once, Daily, Weekdays, Weekends, Custom };
enum class TimeSound : uint8_t { Roger, Digital, Retro, Soft, Alarm, Cyber, Bell, Arcade, Count };
enum class AlertKind : uint8_t { None, Countdown, Alarm };

struct NotificationSettings {
    TimeSound profile = TimeSound::Alarm;
    uint8_t volume = 102;
    uint16_t seconds = 30, interval = 3;
    bool sound = true, untilDismissed = false, wake = true, screen = true, repeat = true, fade = false;
    LedEventSettings led{true, LedPattern::Double, 2, 64, 0xffbf40, 1000, 150, 3};
};

struct Alarm {
    uint32_t id = 0;
    char name[AlarmNameBytes] = "Alarm";
    uint8_t hour = 6, minute = 0, weekdays = 0x7f;
    AlarmRepeat repeat = AlarmRepeat::Daily;
    uint16_t year = 2026;
    uint8_t month = 1, day = 1;
    TimeSound profile = TimeSound::Alarm;
    uint8_t volume = 102, snoozeMinutes = 5, maxSnoozes = 3;
    uint16_t seconds = 30;
    bool enabled = true, sound = true, led = true, wake = true, snooze = true;
};

struct TimeSettings {
    TimePrecision precision = TimePrecision::Centiseconds;
    LedEventSettings laps[unsigned(LapEvent::Count)] = {
        {true, LedPattern::Solid, 3, 64, 0, 500, 140, 3},
        {true, LedPattern::Double, 0, 64, 0, 500, 140, 3},
        {true, LedPattern::Solid, 1, 64, 0, 250, 140, 3},
        {true, LedPattern::Double, 2, 64, 0, 500, 140, 3},
        {true, LedPattern::Single, 5, 64, 0, 500, 140, 3},
    };
    uint32_t countdownSeconds = 300, nextId = 1;
    bool repeatCountdown = false, showWatch = true, showCountdown = true, showAlarm = true;
    NotificationSettings countdown, alarm;
    Alarm alarms[AlarmCapacity];
};

struct Lap {
    uint64_t split = 0, total = 0;
    uint32_t number = 0;
};

class Stopwatch {
public:
    TimerState state() const { return phase; }
    uint64_t elapsed(uint64_t now) const;
    LapEvent toggle(uint64_t now);
    bool stop(uint64_t now);
    void reset();
    bool lap(uint64_t now);
    unsigned count() const { return used; }
    const Lap& at(unsigned index) const { return history[(cursor + LapCapacity - used + index) % LapCapacity]; }
private:
    TimerState phase = TimerState::Ready;
    uint64_t accumulated = 0, started = 0, lastLap = 0;
    Lap history[LapCapacity];
    unsigned cursor = 0, used = 0;
    uint32_t number = 0;
};

class Countdown {
public:
    TimerState state() const { return phase; }
    uint64_t remaining(uint64_t now) const;
    uint32_t total() const { return duration; }
    void toggle(uint64_t now, uint32_t seconds, bool repeat);
    void start(uint64_t now, uint32_t seconds, bool repeat);
    void cancel();
    bool update(uint64_t now);
private:
    TimerState phase = TimerState::Ready;
    uint64_t deadline = 0, frozen = 0;
    uint32_t duration = 0;
    bool repeats = false;
};

struct WallTime {
    int64_t utc = 0;
    int offset = 0;
    bool reliable = false;
};

struct ActiveAlert {
    AlertKind kind = AlertKind::None;
    NotificationSettings options;
    Alarm alarm;
    uint64_t started = 0;
    uint8_t slot = 0, snoozes = 0;
};

class TimeService {
public:
    Stopwatch watch;
    Countdown timer;

    // Returns true only when an enabled schedule changed and needs to be saved.
    bool update(uint64_t now, WallTime wall, TimeSettings& settings);
    void cancelCountdown() { timer.cancel(); countdownPending = false; }
    void clockChanged() { observed = false; }
    bool beginAlert(uint64_t now, const TimeSettings& settings);
    void deferAlert();
    bool snooze(uint64_t now);
    void dismiss() { current.kind = AlertKind::None; }
    bool expired(uint64_t now, bool critical) const;
    bool soundDue(uint64_t now);
    void changedAlarm(unsigned slot);
    bool pending() const { return countdownPending || alarmPending; }
    const ActiveAlert& alert() const { return current; }
    int64_t nextAlarm(WallTime wall, const TimeSettings& settings) const;

private:
    struct AlarmRun {
        uint32_t id = 0;
        int64_t lastDay = -1;
        uint64_t snoozeAt = 0;
        uint8_t snoozes = 0;
    };
    AlarmRun runs[AlarmCapacity];
    ActiveAlert current;
    uint16_t alarmPending = 0;
    bool countdownPending = false, observed = false;
    int64_t lastMinute = 0;
    int lastOffset = 0;
    uint64_t nextSound = 0;
};

bool validAlarmDate(const Alarm& alarm);
const char* alarmRepeatName(AlarmRepeat repeat);
void formatElapsed(uint64_t ms, TimePrecision precision, char* out, size_t size);

}
