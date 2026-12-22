#include "TimeControl.h"
#include <algorithm>
#include <cstdio>

namespace mnx {
namespace {
constexpr int64_t Day = 86400;
bool matchesDay(const Alarm& alarm, const DateTime& local) {
    const auto day = weekday(local);
    if (day < 0) return false;
    switch (alarm.repeat) {
        case AlarmRepeat::Once: return local.year == alarm.year && local.month == alarm.month && local.day == alarm.day;
        case AlarmRepeat::Daily: return true;
        case AlarmRepeat::Weekdays: return day >= 1 && day <= 5;
        case AlarmRepeat::Weekends: return day == 0 || day == 6;
        case AlarmRepeat::Custom: return (alarm.weekdays & (1u << day)) != 0;
    }
    return false;
}
}

uint64_t Stopwatch::elapsed(uint64_t now) const {
    return accumulated + (phase == TimerState::Running ? now - started : 0);
}

LapEvent Stopwatch::toggle(uint64_t now) {
    if (phase == TimerState::Running) {
        accumulated = elapsed(now);
        phase = TimerState::Paused;
        return LapEvent::Stop;
    }
    const auto event = phase == TimerState::Ready ? LapEvent::Start : LapEvent::Resume;
    started = now;
    phase = TimerState::Running;
    return event;
}

bool Stopwatch::stop(uint64_t now) {
    if (phase != TimerState::Running && phase != TimerState::Paused) return false;
    accumulated = elapsed(now);
    phase = TimerState::Stopped;
    return true;
}

void Stopwatch::reset() {
    accumulated = started = lastLap = 0;
    cursor = used = number = 0;
    phase = TimerState::Ready;
}

bool Stopwatch::lap(uint64_t now) {
    if (phase != TimerState::Running) return false;
    const auto total = elapsed(now);
    auto& result = history[cursor];
    result.split = total - lastLap;
    result.total = total;
    result.number = ++number;
    cursor = (cursor + 1) % LapCapacity;
    if (used < LapCapacity) ++used;
    lastLap = total;
    return true;
}

uint64_t Countdown::remaining(uint64_t now) const {
    if (phase == TimerState::Running) return now < deadline ? deadline - now : 0;
    return phase == TimerState::Paused ? frozen : 0;
}

void Countdown::start(uint64_t now, uint32_t seconds, bool repeat) {
    if (!seconds || seconds > MaxCountdownSeconds) return;
    duration = seconds;
    repeats = repeat;
    deadline = now + uint64_t(duration) * 1000;
    frozen = 0;
    phase = TimerState::Running;
}

void Countdown::toggle(uint64_t now, uint32_t seconds, bool repeat) {
    if (phase == TimerState::Running) {
        frozen = remaining(now);
        phase = TimerState::Paused;
    } else if (phase == TimerState::Paused) {
        deadline = now + frozen;
        phase = TimerState::Running;
    } else start(now, seconds, repeat);
}

void Countdown::cancel() {
    phase = TimerState::Ready;
    duration = 0;
    frozen = deadline = 0;
}

bool Countdown::update(uint64_t now) {
    if (phase != TimerState::Running || now < deadline) return false;
    if (repeats) {
        const auto period = uint64_t(duration) * 1000;
        deadline += ((now - deadline) / period + 1) * period;
    } else phase = TimerState::Done;
    return true;
}

bool TimeService::update(uint64_t now, WallTime wall, TimeSettings& settings) {
    countdownPending |= timer.update(now);
    DateTime local;
    const bool known = wall.reliable && wall.utc >= FirstEpoch - Day && wall.utc < EndEpoch + Day
        && wall.offset >= -840 && wall.offset <= 840;
    const auto minute = wall.utc / 60;
    const bool check = known && observed && minute == lastMinute + 1 && lastOffset == wall.offset
        && fromUtc(wall.utc, wall.offset, local);
    const auto localDay = known ? (wall.utc + int64_t(wall.offset) * 60) / Day : 0;
    observed = known;
    lastMinute = minute;
    lastOffset = wall.offset;
    bool changed = false;
    for (unsigned slot = 0; slot < AlarmCapacity; ++slot) {
        auto& alarm = settings.alarms[slot];
        auto& run = runs[slot];
        if (run.id != alarm.id) {
            changedAlarm(slot);
            run = {};
            run.id = alarm.id;
        }
        if (!alarm.id) continue;
        if (run.snoozeAt && now >= run.snoozeAt) {
            run.snoozeAt = 0;
            alarmPending |= 1u << slot;
        }
        if (check && alarm.enabled && localDay > run.lastDay && alarm.hour == local.hour
            && alarm.minute == local.minute && matchesDay(alarm, local)) {
            run.lastDay = localDay;
            run.snoozeAt = 0;
            run.snoozes = 0;
            alarmPending |= 1u << slot;
            if (alarm.repeat == AlarmRepeat::Once) {
                alarm.enabled = false;
                changed = true;
            }
        }
    }
    return changed;
}

void TimeService::changedAlarm(unsigned slot) {
    alarmPending &= ~(1u << slot);
    // Keep the duplicate guard when the same ID is edited.
    runs[slot].snoozeAt = 0;
    runs[slot].snoozes = 0;
    if (current.kind == AlertKind::Alarm && current.slot == slot) dismiss();
}

bool TimeService::beginAlert(uint64_t now, const TimeSettings& settings) {
    if (current.kind != AlertKind::None || !pending()) return false;
    current = {};
    current.started = nextSound = now;
    for (unsigned slot = 0; slot < AlarmCapacity; ++slot) {
        if (!(alarmPending & (1u << slot))) continue;
        alarmPending &= ~(1u << slot);
        current.kind = AlertKind::Alarm;
        current.slot = slot;
        current.alarm = settings.alarms[slot];
        current.snoozes = runs[slot].snoozes;
        current.options = settings.alarm;
        current.options.profile = current.alarm.profile;
        current.options.volume = current.alarm.volume;
        current.options.seconds = current.alarm.seconds;
        current.options.sound &= current.alarm.sound;
        current.options.led.enabled &= current.alarm.led;
        current.options.wake = current.alarm.wake;
        return true;
    }
    current.kind = AlertKind::Countdown;
    current.options = settings.countdown;
    countdownPending = false;
    return true;
}

void TimeService::deferAlert() {
    if (current.kind == AlertKind::Countdown) countdownPending = true;
    if (current.kind == AlertKind::Alarm) alarmPending |= 1u << current.slot;
    dismiss();
}

bool TimeService::snooze(uint64_t now) {
    if (current.kind != AlertKind::Alarm || !current.alarm.snooze
        || current.snoozes >= current.alarm.maxSnoozes) return false;
    auto& run = runs[current.slot];
    run.snoozeAt = now + uint64_t(current.alarm.snoozeMinutes) * 60000;
    run.snoozes = current.snoozes + 1;
    dismiss();
    return true;
}

bool TimeService::expired(uint64_t now, bool critical) const {
    if (current.kind == AlertKind::None) return false;
    const auto elapsed = now - current.started;
    return critical || (!current.options.untilDismissed && elapsed >= uint64_t(current.options.seconds) * 1000);
}

bool TimeService::soundDue(uint64_t now) {
    if (current.kind == AlertKind::None || !current.options.sound || !current.options.volume || now < nextSound) return false;
    nextSound = current.options.repeat ? now + uint64_t(std::max<uint16_t>(1, current.options.interval)) * 1000 : UINT64_MAX;
    return true;
}

int64_t TimeService::nextAlarm(WallTime wall, const TimeSettings& settings) const {
    DateTime day;
    if (!wall.reliable || !fromUtc(wall.utc, wall.offset, day)) return 0;
    const auto localNow = wall.utc + int64_t(wall.offset) * 60;
    const auto start = localNow / Day * Day - int64_t(wall.offset) * 60;
    int64_t earliest = 0;
    for (unsigned slot = 0; slot < AlarmCapacity; ++slot) {
        const auto& alarm = settings.alarms[slot];
        if (!alarm.id || !alarm.enabled) continue;
        if (alarm.repeat == AlarmRepeat::Once) {
            DateTime date;
            date.year = alarm.year; date.month = alarm.month; date.day = alarm.day;
            date.hour = alarm.hour; date.minute = alarm.minute; date.offset = wall.offset;
            int64_t candidate;
            if (toUtc(date, candidate) && candidate > wall.utc && (!earliest || candidate < earliest))
                earliest = candidate;
            continue;
        }
        const int64_t firstDay = runs[slot].id == alarm.id
            ? std::max<int64_t>(0, runs[slot].lastDay - localNow / Day + 1) : 0;
        for (auto delta = firstDay; delta <= firstDay + 7; ++delta) {
            const auto candidate = start + delta * Day + (alarm.hour * 60 + alarm.minute) * 60;
            if (candidate <= wall.utc || (earliest && candidate >= earliest)
                || (localNow / Day + delta <= runs[slot].lastDay && runs[slot].id == alarm.id)) continue;
            if (fromUtc(candidate, wall.offset, day) && matchesDay(alarm, day)) earliest = candidate;
        }
    }
    return earliest;
}

bool validAlarmDate(const Alarm& alarm) {
    DateTime date;
    date.year = alarm.year; date.month = alarm.month; date.day = alarm.day;
    date.hour = alarm.hour; date.minute = alarm.minute;
    int64_t epoch;
    return toUtc(date, epoch);
}

const char* alarmRepeatName(AlarmRepeat repeat) {
    constexpr const char* names[] = {"Once", "Daily", "Weekdays", "Weekend", "Custom days"};
    return unsigned(repeat) < 5 ? names[unsigned(repeat)] : "--";
}

void formatElapsed(uint64_t ms, TimePrecision precision, char* out, size_t size) {
    const auto seconds = ms / 1000;
    const auto hours = (unsigned long long)(seconds / 3600);
    const auto minutes = (unsigned long long)(seconds / 60);
    const auto sec = unsigned(seconds % 60), cs = unsigned(ms / 10 % 100);
    switch (precision) {
        case TimePrecision::Minutes: snprintf(out, size, "%02llu:%02u", minutes, sec); break;
        case TimePrecision::Centiseconds: snprintf(out, size, "%02llu:%02u.%02u", minutes, sec, cs); break;
        case TimePrecision::Hours: snprintf(out, size, "%02llu:%02llu:%02u", hours, minutes % 60, sec); break;
        case TimePrecision::HoursCentiseconds: snprintf(out, size, "%02llu:%02llu:%02u.%02u", hours, minutes % 60, sec, cs); break;
    }
}

}
