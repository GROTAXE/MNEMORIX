#include "App.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifndef MNX_HOST
#include <esp_timer.h>
#endif

namespace mnx {
uint64_t App::timeMillis() {
#ifdef MNX_HOST
    return millis();
#else
    return uint64_t(esp_timer_get_time()) / 1000;
#endif
}

namespace {
constexpr uint32_t Presets[] = {30, 60, 180, 300, 600, 900, 1500, 1800, 2700, 3600};
constexpr int CustomPreset = sizeof(Presets) / sizeof(*Presets);
constexpr const char* WatchOptions[] = {"Start / Pause", "Stop", "Reset", "Lap / Split", "Lap history", "Precision", "LED feedback", "Settings"};
constexpr const char* TimerOptions[] = {"Start / Pause", "Reset", "Cancel", "Restart", "Set duration", "Notifications", "Settings"};
constexpr int WatchLast = sizeof(WatchOptions) / sizeof(*WatchOptions) - 1;
constexpr int TimerLast = sizeof(TimerOptions) / sizeof(*TimerOptions) - 1;
constexpr const char* Utilities[] = {"Stopwatch Settings", "Timer Settings", "Alarm Settings",
    "Sound Library", "Notification Settings", "Background Operation"};
constexpr const char* Precision[] = {"MM:SS", "MM:SS.hh", "HH:MM:SS", "HH:MM:SS.hh"};
constexpr const char* Days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
constexpr const char* AlarmRows[] = {"Name", "Enabled", "Hour", "Minute", "Repeat", "Year", "Month", "Day", "Custom days",
    "Sound", "Sound profile", "Volume", "Sound duration", "LED", "Wake display", "Snooze", "Snooze minutes",
    "Maximum snoozes", "Save alarm", "Delete alarm"};
constexpr const char* NotifyRows[] = {"Sound", "Sound profile", "Volume", "Alert duration", "Repeat interval",
    "Until dismissed", "Wake display", "Completion screen", "LED notification", "Repeat sound", "Sound fade-in", "Preview", "Save"};
constexpr const char* LedRows[] = {"Enabled", "Color", "Brightness", "Pattern", "Duration (ms)", "Interval (ms)",
    "Custom red", "Custom green", "Custom blue", "Preview", "Save"};
constexpr const char* EventRows[] = {"Start", "Pause / Stop", "Resume", "Lap", "Reset"};

constexpr int AlarmSave = 18, AlarmDelete = 19;

int cycleValue(int value, int lo, int hi, int step) {
    return value + step < lo ? hi : value + step > hi ? lo : value + step;
}

void word(ControlRow& row, const char* value) { snprintf(row.value, sizeof(row.value), "%s", value); }
void number(ControlRow& row, unsigned value) { snprintf(row.value, sizeof(row.value), "%u", value); }
void enabled(ControlRow& row, bool value) { word(row, value ? "ON" : "OFF"); }
void volume(ControlRow& row, uint8_t value) { snprintf(row.value, sizeof(row.value), "%u%%", (unsigned(value) * 100 + 127) / 255); }

const char* timerState(TimerState state) {
    switch (state) {
        case TimerState::Running: return "RUNNING";
        case TimerState::Paused: return "PAUSED";
        case TimerState::Stopped: return "STOPPED";
        case TimerState::Done: return "DONE";
        default: return "READY";
    }
}

const char* toggleText(TimerState state) {
    return state == TimerState::Running ? "Pause" : state == TimerState::Paused ? "Resume" : "Start";
}

void timeOfDay(char* out, size_t size, int hour, int minute) {
    snprintf(out, size, "%02d:%02d", hour, minute);
}

DateTime alarmDate(const Alarm& alarm, int offset = 0) {
    DateTime date;
    date.year = alarm.year; date.month = alarm.month; date.day = alarm.day;
    date.hour = alarm.hour; date.minute = alarm.minute; date.offset = offset;
    return date;
}
}

bool App::timeEditing() const {
    if (screen != Screen::Time) return false;
    switch (timePage) {
        case TimePage::Duration: case TimePage::Alarm: case TimePage::Name: case TimePage::Delete:
        case TimePage::Sound: case TimePage::Led: case TimePage::Notify: case TimePage::LapLed:
        case TimePage::DashboardOptions: case TimePage::WatchSettings: case TimePage::TimerSettings:
        case TimePage::AlarmSettings: case TimePage::Background: return true;
        default: return false;
    }
}

void App::openTimePage(TimePage page, int row) {
    if (screen != Screen::Time) {
        timeOrigin = screen == Screen::Settings ? Screen::Settings : Screen::Home;
        timeDepth = 0;
    } else {
        if (timeDepth >= sizeof(timeParents) / sizeof(*timeParents)) { message = "Return to previous page"; return; }
        timeParents[timeDepth++] = {timePage, timeRow};
    }
    timePage = page;
    timeRow = row;
    show(Screen::Time);
}

void App::backTimePage() {
    if (!timeDepth) { show(timeOrigin); return; }
    const auto& parent = timeParents[--timeDepth];
    timePage = parent.page;
    timeRow = parent.row;
    show(Screen::Time);
}

void App::clearTimeAlert() {
    if (sound.notifying()) sound.cancel();
    led.cancelSignal(RgbOwner::Alert);
    led.cancelAnimation(RgbOwner::Alert);
    if (alertOverlay) { alertOverlay = false; dirty = true; }
}

bool App::handleAlert(const Key& key) {
    if (!alertOverlay) return false;
    if (key.space && time.snooze(timeMillis())) clearTimeAlert();
    else if (key.enter || key.back) { time.dismiss(); clearTimeAlert(); }
    return true;
}

void App::pollTime(uint32_t now) {
    const auto previous = time.timer.state();
    if (time.update(timeMillis(), settings.wallTime(), settings.time)) {
        timeConfigDirty = true;
        lastTimeSave = now - 30000;
        if (screen == Screen::Time) dirty = true;
    }
    if (screen == Screen::Time && previous != time.timer.state()) dirty = true;
}

void App::updateTime(uint32_t now) {
    const auto monotonic = timeMillis();
    if (time.alert().kind == AlertKind::None && alertOverlay) clearTimeAlert();
    const bool playback = screen == Screen::Player
        && (player.state() == PlayState::Playing || player.state() == PlayState::Paused);
    const bool waiting = session || screen == Screen::Recording || (playback && !music.active) || screen == Screen::Error;
    if (waiting && time.alert().kind != AlertKind::None) {
        time.deferAlert();
        clearTimeAlert();
    }
    const bool critical = battery.status().critical;
    if (critical) led.cancelSignal();
    if (time.expired(monotonic, critical)) {
        time.dismiss();
        clearTimeAlert();
    }
    const bool editingAlert = timeEditing() || networkEditing() || rgbEditing() || screen == Screen::Edit || screen == Screen::Clock
        || screen == Screen::Assign || screen == Screen::Confirm || screen == Screen::Brightness
        || screen == Screen::Storage || screen == Screen::DashboardSettings || screen == Screen::DashboardPreview
        || ledTesting || displayPreview;
    if (!waiting && !editingAlert && !critical && screen != Screen::Boot && !recovering && !sound.active()
        && time.beginAlert(monotonic, settings.time)) {
        stopBeat();
        if (reacting) stopReactor("Stopped for notification");
        if (radioActive()) stopRadio();
        if (playback && music.active) {
            player.close();
            if (volumeDirty) { persist(); volumeDirty = false; }
            show(Screen::Library);
        }
        const auto& options = time.alert().options;
        if (options.wake) power.wake(now);
        alertOverlay = options.screen;
        const auto event = time.alert().kind == AlertKind::Alarm ? RgbEvent::Alarm : RgbEvent::Timer;
        led.signal(options.led, now, RgbOwner::Alert);
        emitRgb(event, now, &options.led);
        dirty = true;
    }
    if (!waiting && !critical && time.alert().kind != AlertKind::None) {
        if (alertOverlay && time.alert().options.wake) power.activity(now);
        if (!sound.active() && time.soundDue(monotonic))
            sound.notification(time.alert().options.profile, time.alert().options.volume, time.alert().options.fade);
    }
    if (timeConfigDirty && !waiting && !recovering && storage.ready() && now - lastTimeSave >= 30000) {
        lastTimeSave = now;
        PowerManager::Lease lease(power, PowerOwner::Storage);
        timeConfigDirty = !settings.save();
        if (timeConfigDirty) Serial.println("MNX TIME: could not persist one-time alarm state");
    }
}

void App::signalWatch(LapEvent event) {
    if (session || battery.status().critical || time.alert().kind != AlertKind::None) return;
    const auto now = millis();
    const auto& pattern = settings.time.laps[unsigned(event)];
    led.signal(pattern, now);
    if (event == LapEvent::Start) emitRgb(RgbEvent::WatchStart, now, &pattern);
    if (event == LapEvent::Stop) emitRgb(RgbEvent::WatchStop, now, &pattern);
}

void App::editTimeAlarm(int slot) {
    alarmSlot = slot;
    alarmDay = 0;
    alarmDraft = settings.time.alarms[slot];
    if (!alarmDraft.id) {
        const auto date = settings.dateTime();
        alarmDraft.year = date.year;
        alarmDraft.month = date.month;
        alarmDraft.day = date.day;
        const auto& defaults = settings.time.alarm;
        alarmDraft.profile = defaults.profile;
        alarmDraft.volume = defaults.volume;
        alarmDraft.seconds = defaults.seconds;
        alarmDraft.wake = defaults.wake;
    }
    openTimePage(TimePage::Alarm);
}

void App::saveTimeAlarm() {
    if (!validAlarmDate(alarmDraft) || (alarmDraft.repeat == AlarmRepeat::Custom && !alarmDraft.weekdays)) {
        message = "Check date and days";
        return;
    }
    const auto wall = settings.wallTime();
    if (alarmDraft.enabled && alarmDraft.repeat == AlarmRepeat::Once && wall.reliable) {
        int64_t epoch = 0;
        if (!toUtc(alarmDate(alarmDraft, wall.offset), epoch) || epoch <= wall.utc) {
            message = "Choose a future date";
            return;
        }
    }
    auto& t = settings.time;
    const auto previous = t.alarms[alarmSlot];
    const auto priorId = t.nextId;
    if (!alarmDraft.id) {
        bool duplicate;
        do {
            alarmDraft.id = t.nextId++;
            if (!t.nextId) t.nextId = 1;
            duplicate = false;
            for (const auto& alarm : t.alarms) duplicate |= alarm.id == alarmDraft.id;
        } while (duplicate);
    }
    t.alarms[alarmSlot] = alarmDraft;
    if (!persist()) {
        t.alarms[alarmSlot] = previous;
        t.nextId = priorId;
        if (!previous.id) alarmDraft.id = 0;
        return;
    }
    if (time.alert().kind == AlertKind::Alarm && time.alert().slot == alarmSlot) clearTimeAlert();
    time.changedAlarm(alarmSlot);
    backTimePage();
    timeRow = alarmSlot;
}

void App::exportTimeLaps() {
    if (!time.watch.count() || recovering || !storage.ready()) { message = "Need laps and ready SD"; return; }
    PowerManager::Lease lease(power, PowerOwner::Storage);
    constexpr const char* dir = "/sd/MNEMORIX/TIME";
    struct stat status {};
    const int result = stat(dir, &status);
    if (result == 0 ? !S_ISDIR(status.st_mode) : (errno != ENOENT || mkdir(dir, 0777) != 0)) {
        message = "Could not open TIME folder";
        return;
    }
    char path[64];
    int fd = -1;
    const auto seed = uint32_t(timeMillis());
    for (unsigned attempt = 0; attempt < 16; ++attempt) {
        snprintf(path, sizeof(path), "%s/laps-%08lx.csv", dir, (unsigned long)(seed + attempt));
        fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
        if (fd >= 0 || errno != EEXIST) break;
    }
    if (fd < 0) { message = "Could not create CSV"; return; }
    constexpr char header[] = "lap,split_ms,elapsed_ms\n";
    bool ok = writeAll(fd, header, sizeof(header) - 1);
    for (unsigned i = 0; ok && i < time.watch.count(); ++i) {
        const auto& lap = time.watch.at(i);
        char row[64];
        const int length = snprintf(row, sizeof(row), "%lu,%llu,%llu\n", (unsigned long)lap.number,
            (unsigned long long)lap.split, (unsigned long long)lap.total);
        ok = length > 0 && length < int(sizeof(row)) && writeAll(fd, row, length);
    }
    ok = ok && fsync(fd) == 0;
    ok = close(fd) == 0 && ok;
    if (!ok) unlink(path);
    message = ok ? "Saved CSV in MNEMORIX/TIME" : "CSV write failed";
}

void App::handleTime(const Key& key) {
    auto& t = settings.time;
    const auto now = timeMillis();
    const auto c = std::tolower(static_cast<unsigned char>(key.text));
    const auto scroll = [&](int count) {
        if (key.y) { timeRow = cycleValue(timeRow, 0, count - 1, key.y); message = nullptr; }
    };
    const int step = key.x;
    const auto notify = [&](TimeTarget target) {
        timeTarget = target;
        notificationDraft = target == TimeTarget::Countdown ? t.countdown : t.alarm;
        openTimePage(TimePage::Notify);
    };
    const auto profile = [&](TimeTarget target, TimeSound active) {
        timeTarget = target;
        openTimePage(TimePage::Sound, int(active));
    };
    const auto setPrecision = [&](int delta) {
        const auto previous = t.precision;
        t.precision = TimePrecision(cycleValue(int(previous), 0, 3, delta));
        if (!persist()) t.precision = previous;
    };
    const auto duration = [&]() {
        durationDraft = t.countdownSeconds;
        durationRepeatDraft = t.repeatCountdown;
        durationPreset = CustomPreset;
        for (int i = 0; i < CustomPreset; ++i) if (Presets[i] == durationDraft) durationPreset = i;
        openTimePage(TimePage::Duration);
    };
    if (key.back) {
        if ((timePage == TimePage::Sound || timePage == TimePage::Notify)
            && time.alert().kind == AlertKind::None && sound.notifying()) sound.cancel();
        if (timePage == TimePage::Led || timePage == TimePage::Notify) led.cancelSignal(RgbOwner::Preview);
        backTimePage();
        return;
    }
    if (key.tab) {
        if (timePage == TimePage::Watch) { openTimePage(TimePage::WatchSettings); return; }
        if (timePage == TimePage::Countdown) { openTimePage(TimePage::TimerSettings); return; }
        if (timePage == TimePage::Alarms) { notify(TimeTarget::AlarmDefaults); return; }
    }
    switch (timePage) {
        case TimePage::Utilities:
            scroll(sizeof(Utilities) / sizeof(*Utilities));
            if (!key.enter) return;
            switch (timeRow) {
                case 0: openTimePage(TimePage::WatchSettings); break;
                case 1: openTimePage(TimePage::TimerSettings); break;
                case 2: openTimePage(TimePage::AlarmSettings); break;
                case 3: profile(TimeTarget::Library, t.countdown.profile); break;
                case 4: openTimePage(TimePage::Notifications); break;
                case 5: openTimePage(TimePage::Background); break;
            }
            return;
        case TimePage::WatchSettings:
            scroll(2);
            if (!timeRow && (step || key.enter)) setPrecision(step ? step : 1);
            else if (timeRow && key.enter) openTimePage(TimePage::LapLed);
            return;
        case TimePage::TimerSettings:
            scroll(2);
            if (key.enter) {
                if (timeRow) notify(TimeTarget::Countdown);
                else duration();
            }
            return;
        case TimePage::AlarmSettings:
            scroll(2);
            if (key.enter) {
                if (timeRow) notify(TimeTarget::AlarmDefaults);
                else openTimePage(TimePage::Alarms);
            }
            return;
        case TimePage::Notifications:
            scroll(3);
            if (!key.enter) return;
            if (timeRow == 0) {
                if (time.alert().kind != AlertKind::None) { alertOverlay = true; dirty = true; }
                else message = time.pending() ? "Alert queued" : "No active alerts";
            } else notify(timeRow == 1 ? TimeTarget::Countdown : TimeTarget::AlarmDefaults);
            return;
        case TimePage::Background:
            scroll(6);
            if (timeRow == 5 && key.enter) openTimePage(TimePage::DashboardOptions);
            else if ((timeRow == 3 || timeRow == 4) && (step || key.enter)) {
                bool& wake = timeRow == 3 ? t.countdown.wake : t.alarm.wake;
                wake = !wake;
                if (!persist()) wake = !wake;
            }
            return;
        case TimePage::Watch: {
            if (step || key.y) { timeRow = cycleValue(timeRow, 0, WatchLast, step ? step : key.y); message = nullptr; }
            int action = key.enter || key.space ? timeRow : c == 'l' ? 3 : c == 'r' ? 2 : -1;
            switch (action) {
                case 0: signalWatch(time.watch.toggle(now)); break;
                case 1: if (time.watch.stop(now)) signalWatch(LapEvent::Stop); break;
                case 2: time.watch.reset(); signalWatch(LapEvent::Reset); break;
                case 3: if (time.watch.lap(now)) signalWatch(LapEvent::Lap); break;
                case 4: openTimePage(TimePage::Laps, time.watch.count() ? time.watch.count() - 1 : 0); break;
                case 5: setPrecision(1); break;
                case 6: openTimePage(TimePage::LapLed); break;
                case 7: openTimePage(TimePage::WatchSettings); break;
            }
            return;
        }
        case TimePage::Laps:
            scroll(int(time.watch.count()) + 1);
            if (key.enter && timeRow == int(time.watch.count())) exportTimeLaps();
            return;
        case TimePage::Countdown:
            if (step || key.y) timeRow = cycleValue(timeRow, 0, TimerLast, step ? step : key.y);
            if (!key.enter && !key.space && c != 'r') return;
            switch (c == 'r' ? 1 : timeRow) {
                case 0: time.timer.toggle(now, t.countdownSeconds, t.repeatCountdown); break;
                case 1: time.cancelCountdown(); break;
                case 2: time.cancelCountdown(); backTimePage(); break;
                case 3:
                    time.cancelCountdown();
                    time.timer.start(now, t.countdownSeconds, t.repeatCountdown);
                    break;
                case 4: duration(); break;
                case 5: notify(TimeTarget::Countdown); break;
                case 6: openTimePage(TimePage::TimerSettings); break;
            }
            return;
        case TimePage::Duration:
            scroll(6);
            if (step && timeRow <= 3) {
                if (timeRow == 0) {
                    durationPreset = cycleValue(durationPreset, 0, CustomPreset, step);
                    if (durationPreset < CustomPreset) durationDraft = Presets[durationPreset];
                } else {
                    const int unit = timeRow == 1 ? 3600 : timeRow == 2 ? 60 : 1;
                    const int bound = timeRow == 1 ? 99 : 59;
                    const int value = (durationDraft / unit) % (bound + 1);
                    durationDraft += (cycleValue(value, 0, bound, step) - value) * unit;
                    durationPreset = CustomPreset;
                }
            } else if (timeRow == 4 && (step || key.enter)) durationRepeatDraft = !durationRepeatDraft;
            else if (timeRow == 5 && key.enter) {
                if (!durationDraft) { message = "Set at least one second"; return; }
                const auto previous = t.countdownSeconds;
                const auto priorRepeat = t.repeatCountdown;
                t.countdownSeconds = durationDraft;
                t.repeatCountdown = durationRepeatDraft;
                if (persist()) backTimePage();
                else { t.countdownSeconds = previous; t.repeatCountdown = priorRepeat; }
            }
            return;
        case TimePage::Alarms:
            scroll(AlarmCapacity + 2);
            if (c == 'a' || (key.enter && timeRow == int(AlarmCapacity))) {
                for (unsigned i = 0; i < AlarmCapacity; ++i)
                    if (!t.alarms[i].id) { editTimeAlarm(i); return; }
                message = "All alarm slots are used";
            } else if (key.enter && timeRow == int(AlarmCapacity + 1)) notify(TimeTarget::AlarmDefaults);
            else if (key.enter) editTimeAlarm(timeRow);
            return;
        case TimePage::Alarm: {
            scroll(alarmDraft.id ? 20 : 19);
            if (!step && !key.enter) return;
            auto& alarm = alarmDraft;
            switch (timeRow) {
                case 0:
                    if (key.enter) { strcpy(entry, alarm.name); editorCancel = false; openTimePage(TimePage::Name); }
                    break;
                case 1: alarm.enabled = !alarm.enabled; break;
                case 2: if (step) alarm.hour = cycleValue(alarm.hour, 0, 23, step); break;
                case 3: if (step) alarm.minute = cycleValue(alarm.minute, 0, 59, step); break;
                case 4: if (step) alarm.repeat = AlarmRepeat(cycleValue(int(alarm.repeat), 0, 4, step)); break;
                case 5: case 6: case 7:
                    if (step) {
                        auto date = alarmDate(alarm);
                        adjustDate(date, 7 - timeRow, step);
                        alarm.year = date.year; alarm.month = date.month; alarm.day = date.day;
                    }
                    break;
                case 8:
                    if (step) alarmDay = cycleValue(alarmDay, 0, 6, step);
                    if (key.enter) { alarm.weekdays ^= 1u << alarmDay; alarm.repeat = AlarmRepeat::Custom; }
                    break;
                case 9: alarm.sound = !alarm.sound; break;
                case 10: if (key.enter) profile(TimeTarget::Alarm, alarm.profile); break;
                case 11: if (step) alarm.volume = constrain(int(alarm.volume) + 8 * step, 0, 255); break;
                case 12: if (step) alarm.seconds = constrain(int(alarm.seconds) + step * (key.physical.down(ShiftKey) ? 10 : 1), 1, 300); break;
                case 13: alarm.led = !alarm.led; break;
                case 14: alarm.wake = !alarm.wake; break;
                case 15: alarm.snooze = !alarm.snooze; break;
                case 16: if (step) alarm.snoozeMinutes = constrain(int(alarm.snoozeMinutes) + step, 1, 60); break;
                case 17: if (step) alarm.maxSnoozes = constrain(int(alarm.maxSnoozes) + step, 0, 10); break;
                case AlarmSave: if (key.enter) saveTimeAlarm(); break;
                case AlarmDelete: if (key.enter) openTimePage(TimePage::Delete); break;
            }
            return;
        }
        case TimePage::Name:
            if (key.tab) editorCancel = !editorCancel;
            else if (key.enter) {
                if (!editorCancel && strlen(entry)) strcpy(alarmDraft.name, entry);
                backTimePage();
            } else if (key.erase && strlen(entry)) entry[strlen(entry) - 1] = 0;
            else if (key.text && strlen(entry) < AlarmNameBytes - 1) {
                const auto length = strlen(entry);
                entry[length] = key.text;
                entry[length + 1] = 0;
            }
            return;
        case TimePage::Delete:
            if (step || key.y) timeRow = 1 - timeRow;
            if (key.enter) {
                if (!timeRow) { backTimePage(); return; }
                const Alarm previous = t.alarms[alarmSlot];
                t.alarms[alarmSlot] = {};
                if (persist()) {
                    if (time.alert().kind == AlertKind::Alarm && time.alert().slot == alarmSlot) clearTimeAlert();
                    time.changedAlarm(alarmSlot);
                    backTimePage(); // confirmation to editor
                    backTimePage(); // editor to list
                    timeRow = alarmSlot;
                } else t.alarms[alarmSlot] = previous;
            }
            return;
        case TimePage::Sound:
            scroll(int(TimeSound::Count));
            if (timeTarget == TimeTarget::Library) {
                if ((key.space || c == 'p' || key.enter) && time.alert().kind == AlertKind::None)
                    sound.notification(TimeSound(timeRow), t.countdown.volume, t.countdown.fade);
                return;
            }
            if ((key.space || c == 'p') && time.alert().kind == AlertKind::None) sound.notification(TimeSound(timeRow),
                timeTarget == TimeTarget::Alarm ? alarmDraft.volume : notificationDraft.volume,
                timeTarget == TimeTarget::Alarm ? t.alarm.fade : notificationDraft.fade);
            if (key.enter) {
                if (timeTarget == TimeTarget::Alarm) alarmDraft.profile = TimeSound(timeRow);
                else notificationDraft.profile = TimeSound(timeRow);
                if (time.alert().kind == AlertKind::None && sound.notifying()) sound.cancel();
                backTimePage();
            }
            return;
        case TimePage::Notify: {
            scroll(sizeof(NotifyRows) / sizeof(*NotifyRows));
            if (!step && !key.enter) return;
            auto& n = notificationDraft;
            switch (timeRow) {
                case 0: n.sound = !n.sound; break;
                case 1: if (key.enter) profile(timeTarget, n.profile); break;
                case 2: if (step) n.volume = constrain(int(n.volume) + 8 * step, 0, 255); break;
                case 3: if (step) n.seconds = constrain(int(n.seconds) + step * (key.physical.down(ShiftKey) ? 10 : 1), 1, 300); break;
                case 4: if (step) n.interval = constrain(int(n.interval) + step, 1, 300); break;
                case 5: n.untilDismissed = !n.untilDismissed; break;
                case 6: n.wake = !n.wake; break;
                case 7: n.screen = !n.screen; break;
                case 8: if (key.enter) { timeLedDraft = n.led; openTimePage(TimePage::Led); } break;
                case 9: n.repeat = !n.repeat; break;
                case 10: n.fade = !n.fade; break;
                case 11:
                    if (key.enter) {
                        if (n.sound && time.alert().kind == AlertKind::None) sound.notification(n.profile, n.volume, n.fade);
                        led.signal(n.led, millis(), RgbOwner::Preview);
                    }
                    break;
                case 12:
                    if (key.enter) {
                        auto& target = timeTarget == TimeTarget::Countdown ? t.countdown : t.alarm;
                        const auto previous = target;
                        target = n;
                        if (persist()) {
                            if (time.alert().kind == AlertKind::None && sound.notifying()) sound.cancel();
                            led.cancelSignal(RgbOwner::Preview);
                            backTimePage();
                        } else target = previous;
                    }
                    break;
            }
            return;
        }
        case TimePage::LapLed:
            scroll(5);
            if (key.enter) {
                watchLed = timeRow;
                timeTarget = TimeTarget::Watch;
                timeLedDraft = t.laps[watchLed];
                openTimePage(TimePage::Led);
            }
            return;
        case TimePage::Led: {
            scroll(sizeof(LedRows) / sizeof(*LedRows));
            if (!step && !key.enter) return;
            auto& event = timeLedDraft;
            switch (timeRow) {
                case 0: event.enabled = !event.enabled; break;
                case 1: if (step) event.palette = cycleValue(event.palette, 0, 7, step); break;
                case 2: if (step) event.brightness = constrain(int(event.brightness) + step * 8, 0, 255); break;
                case 3: if (step) event.pattern = LedPattern(cycleValue(int(event.pattern), 0, int(LedPattern::Off), step)); break;
                case 4: if (step) event.durationMs = constrain(int(event.durationMs) + step * 100, 100, int(MaxFeedbackMs)); break;
                case 5: if (step) event.intervalMs = constrain(int(event.intervalMs) + step * 25, 40, 5000); break;
                case 6: case 7: case 8:
                    if (step) {
                        const unsigned shift = 16 - 8 * (timeRow - 6);
                        const int value = (event.custom >> shift) & 255;
                        event.custom = (event.custom & ~(255u << shift))
                            | (uint32_t(constrain(value + 17 * step, 0, 255)) << shift);
                        event.palette = 7;
                    }
                    break;
                case 9:
                    if (key.enter) {
                        if (capabilities.rgbPin < 0) message = "RGB unavailable";
                        else led.signal(event, millis(), RgbOwner::Preview);
                    }
                    break;
                case 10:
                    if (key.enter && timeTarget == TimeTarget::Watch) {
                        const auto previous = t.laps[watchLed];
                        t.laps[watchLed] = event;
                        if (persist()) { led.cancelSignal(RgbOwner::Preview); backTimePage(); }
                        else t.laps[watchLed] = previous;
                    } else if (key.enter) {
                        notificationDraft.led = event;
                        led.cancelSignal(RgbOwner::Preview);
                        backTimePage();
                    }
                    break;
            }
            return;
        }
        case TimePage::Dashboard:
            if (key.tab) show(Screen::Dashboard);
            else if (key.enter) openTimePage(TimePage::DashboardOptions);
            return;
        case TimePage::DashboardOptions:
            scroll(3);
            if (key.enter || step) {
                bool& visible = timeRow == 0 ? t.showWatch : timeRow == 1 ? t.showCountdown : t.showAlarm;
                visible = !visible;
                if (!persist()) visible = !visible;
            }
            return;
    }
}

void App::drawAlert(bool redraw) {
    const auto now = millis();
    if (!redraw && now - timeRefresh < 250) return;
    timeRefresh = now;
    const auto& active = time.alert();
    char digits[16];
    const bool alarm = active.kind == AlertKind::Alarm;
    if (alarm) timeOfDay(digits, sizeof(digits), active.alarm.hour, active.alarm.minute);
    else strcpy(digits, "00:00");
    const auto age = timeMillis() - active.started;
    const auto length = uint32_t(active.options.seconds) * 1000;
    const auto percent = active.options.untilDismissed ? 100u : age < length ? 100 - unsigned(age * 100 / length) : 0u;
    ui.timeAlert(alarm, digits, alarm ? active.alarm.name : "Timer finished",
        alarm && active.alarm.snooze && active.snoozes < active.alarm.maxSnoozes, percent, redraw);
}

void App::drawTime(bool redraw) {
    const auto now = millis();
    const auto monotonic = timeMillis();
    const auto& t = settings.time;
    const bool movingWatch = timePage == TimePage::Watch && time.watch.state() == TimerState::Running;
    const bool movingTimer = timePage == TimePage::Countdown && time.timer.state() == TimerState::Running;
    const bool periodic = timePage == TimePage::Dashboard || timePage == TimePage::Alarms || timePage == TimePage::Notifications || timePage == TimePage::Background;
    if (!redraw && ((!movingWatch && !movingTimer && !periodic)
        || now - timeRefresh < (movingWatch ? 70u : movingTimer ? 170u : 1000u))) return;
    timeRefresh = now;
    if (timePage == TimePage::Watch || timePage == TimePage::Countdown) {
        char digits[28], first[32] = {}, second[32] = {};
        if (timePage == TimePage::Watch) {
            formatElapsed(time.watch.elapsed(monotonic), t.precision, digits, sizeof(digits));
            const auto used = time.watch.count();
            for (unsigned i = 0; i < std::min(used, 2u); ++i) {
                const auto& lap = time.watch.at(used - std::min(used, 2u) + i);
                char split[20];
                formatElapsed(lap.split, TimePrecision::Centiseconds, split, sizeof(split));
                snprintf(i ? second : first, sizeof(first), "LAP %02lu   %.17s", (unsigned long)lap.number, split);
            }
            ui.timeFace(false, digits, timerState(time.watch.state()), first, second,
                message ? message : timeRow == 0 ? toggleText(time.watch.state()) : WatchOptions[timeRow], 0, redraw);
        } else {
            const auto total = time.timer.total() ? time.timer.total() : t.countdownSeconds;
            const auto left = time.timer.state() == TimerState::Ready ? uint64_t(total) * 1000 : time.timer.remaining(monotonic);
            formatElapsed(((left + 999) / 1000) * 1000, total >= 3600 ? TimePrecision::Hours : TimePrecision::Minutes,
                digits, sizeof(digits));
            char duration[18];
            formatElapsed(uint64_t(total) * 1000, total >= 3600 ? TimePrecision::Hours : TimePrecision::Minutes,
                duration, sizeof(duration));
            snprintf(first, sizeof(first), "TOTAL %s", duration);
            snprintf(second, sizeof(second), "%.22s", timeSoundName(t.countdown.profile));
            ui.timeFace(true, digits, timerState(time.timer.state()), first, second,
                timeRow == 0 ? toggleText(time.timer.state()) : TimerOptions[timeRow],
                unsigned(left * 100 / (uint64_t(total) * 1000)), redraw);
        }
        return;
    }
    if (timePage == TimePage::Name) {
        ui.editor("ALARM NAME", entry, "Enter saves the draft name", message, editorCancel);
        return;
    }
    if (timePage == TimePage::Delete) {
        ui.confirm("DELETE ALARM?", alarmDraft.name, "DELETE", timeRow != 0);
        return;
    }

    ControlRow rows[LapCapacity + 1];
    const char* heading = "TIME CONTROL";
    const char* tip = "ENTER Open";
    int count = 0;
    const auto labels = [&](const char* const* names, int size) {
        count = size;
        for (int i = 0; i < count; ++i) rows[i].label = names[i];
    };
    const auto wall = settings.wallTime();
    const auto next = time.nextAlarm(wall, t);
    DateTime deadline;
    const bool hasNext = next && fromUtc(next, wall.offset, deadline);
    char alarmTip[28];
    char nextText[21] = "None scheduled";
    if (!wall.reliable) strcpy(nextText, "Set Date & Time");
    else if (hasNext) snprintf(nextText, sizeof(nextText), "%s %02d:%02d",
        weekdayName(weekday(deadline)), deadline.hour, deadline.minute);
    char lapNames[LapCapacity][15];
    switch (timePage) {
        case TimePage::Utilities:
            heading = "TIME UTILITIES";
            labels(Utilities, sizeof(Utilities) / sizeof(*Utilities));
            break;
        case TimePage::WatchSettings:
            heading = "STOPWATCH SETTINGS";
            rows[count++].label = "Precision";
            word(rows[0], Precision[unsigned(t.precision)]);
            rows[count++].label = "LED feedback";
            tip = "< > Change   ENTER Select";
            break;
        case TimePage::TimerSettings:
            heading = "TIMER SETTINGS";
            rows[count++].label = "Set duration";
            formatElapsed(uint64_t(t.countdownSeconds) * 1000, TimePrecision::Hours, rows[0].value, sizeof(rows[0].value));
            rows[count++].label = "Notifications";
            break;
        case TimePage::AlarmSettings:
            heading = "ALARM SETTINGS";
            rows[count++].label = "Saved alarms";
            rows[count++].label = "Alarm defaults";
            break;
        case TimePage::Notifications:
            heading = "NOTIFICATION SETTINGS";
            rows[count++].label = "Active alert";
            word(rows[0], time.alert().kind != AlertKind::None ? "ACTIVE" : time.pending() ? "QUEUED" : "--");
            rows[count++].label = "Timer";
            rows[count++].label = "Alarm defaults";
            break;
        case TimePage::Background: {
            heading = "BACKGROUND OPERATION";
            constexpr const char* names[] = {"Stopwatch", "Countdown", "Alarm scheduler", "Timer wake", "New alarm wake", "Dashboard options"};
            labels(names, 6);
            word(rows[0], timerState(time.watch.state()));
            word(rows[1], timerState(time.timer.state()));
            word(rows[2], wall.reliable ? "ACTIVE" : "SET CLOCK");
            enabled(rows[3], t.countdown.wake);
            enabled(rows[4], t.alarm.wake);
            tip = timeRow < 3 ? "Runs in background" : timeRow == 5 ? "ENTER Options" : "ENTER Toggle";
            break;
        }
        case TimePage::Laps:
            heading = "LAP / SPLIT HISTORY";
            count = time.watch.count() + 1;
            for (int i = 0; i < count - 1; ++i) {
                const auto& lap = time.watch.at(i);
                char elapsed[18], split[18];
                snprintf(lapNames[i], sizeof(lapNames[i]), "LAP %02lu", (unsigned long)lap.number);
                rows[i].label = lapNames[i];
                formatElapsed(lap.split, TimePrecision::Centiseconds, split, sizeof(split));
                formatElapsed(lap.total, TimePrecision::Centiseconds, elapsed, sizeof(elapsed));
                snprintf(rows[i].value, sizeof(rows[i].value), "%.8s / %.9s", split, elapsed);
            }
            rows[count - 1].label = "Export laps to SD";
            tip = "SPLIT / TOTAL";
            break;
        case TimePage::Duration: {
            heading = "SET COUNTDOWN";
            constexpr const char* names[] = {"Preset", "Hours", "Minutes", "Seconds", "Auto restart", "Save duration"};
            labels(names, 6);
            if (durationPreset == CustomPreset) word(rows[0], "Custom");
            else formatElapsed(uint64_t(Presets[durationPreset]) * 1000, TimePrecision::Minutes, rows[0].value, sizeof(rows[0].value));
            number(rows[1], durationDraft / 3600);
            number(rows[2], durationDraft / 60 % 60);
            number(rows[3], durationDraft % 60);
            enabled(rows[4], durationRepeatDraft);
            break;
        }
        case TimePage::Alarms:
            heading = "ALARM CLOCK";
            count = AlarmCapacity + 2;
            for (unsigned i = 0; i < AlarmCapacity; ++i) {
                const auto& alarm = t.alarms[i];
                rows[i].label = alarm.id ? alarm.name : "Empty slot";
                if (alarm.id) snprintf(rows[i].value, sizeof(rows[i].value), "%02u:%02u %s",
                    alarm.hour, alarm.minute, alarm.enabled ? "ON" : "OFF");
            }
            rows[AlarmCapacity].label = "Add alarm";
            rows[AlarmCapacity + 1].label = "Alarm notifications";
            snprintf(alarmTip, sizeof(alarmTip), "%.15s%s", nextText,
                settings.capture.claims(TabKey) ? "" : " TAB Config");
            tip = timeRow == int(AlarmCapacity + 1) ? "ENTER Edit defaults" : alarmTip;
            break;
        case TimePage::Alarm: {
            heading = alarmDraft.id ? "EDIT ALARM" : "NEW ALARM";
            labels(AlarmRows, alarmDraft.id ? 20 : 19);
            const auto& a = alarmDraft;
            word(rows[0], a.name); enabled(rows[1], a.enabled);
            number(rows[2], a.hour); number(rows[3], a.minute); word(rows[4], alarmRepeatName(a.repeat));
            number(rows[5], a.year); word(rows[6], monthName(a.month)); number(rows[7], a.day);
            snprintf(rows[8].value, sizeof(rows[8].value), "%s %s", Days[alarmDay], a.weekdays & (1u << alarmDay) ? "ON" : "OFF");
            enabled(rows[9], a.sound); word(rows[10], timeSoundName(a.profile)); volume(rows[11], a.volume);
            number(rows[12], a.seconds); enabled(rows[13], a.led); enabled(rows[14], a.wake);
            enabled(rows[15], a.snooze); number(rows[16], a.snoozeMinutes); number(rows[17], a.maxSnoozes);
            tip = timeRow == 8 ? "< > Day   ENTER Toggle" : !wall.reliable ? "Set Date & Time" : "ENTER Edit / Save";
            break;
        }
        case TimePage::Sound:
            heading = timeTarget == TimeTarget::Library ? "SOUND LIBRARY" : "SOUND PROFILES";
            count = int(TimeSound::Count);
            for (int i = 0; i < count; ++i) rows[i].label = timeSoundName(TimeSound(i));
            tip = timeTarget == TimeTarget::Library ? "SPACE / ENTER Preview" : "SPACE Preview  ENTER Set";
            break;
        case TimePage::Notify: {
            heading = timeTarget == TimeTarget::Countdown ? "TIMER NOTIFICATIONS" : "ALARM NOTIFICATIONS";
            labels(NotifyRows, sizeof(NotifyRows) / sizeof(*NotifyRows));
            const auto& n = notificationDraft;
            enabled(rows[0], n.sound); word(rows[1], timeSoundName(n.profile)); volume(rows[2], n.volume);
            number(rows[3], n.seconds); number(rows[4], n.interval); enabled(rows[5], n.untilDismissed);
            enabled(rows[6], n.wake); enabled(rows[7], n.screen); enabled(rows[8], n.led.enabled);
            enabled(rows[9], n.repeat); enabled(rows[10], n.fade);
            break;
        }
        case TimePage::LapLed:
            heading = "STOPWATCH RGB EVENTS";
            labels(EventRows, 5);
            for (int i = 0; i < count; ++i) enabled(rows[i], t.laps[i].enabled);
            break;
        case TimePage::Led: {
            heading = "LED NOTIFICATION";
            labels(LedRows, sizeof(LedRows) / sizeof(*LedRows));
            const auto& ledEvent = timeLedDraft;
            enabled(rows[0], ledEvent.enabled); word(rows[1], ledColorName(ledEvent.palette));
            volume(rows[2], ledEvent.brightness); word(rows[3], ledPatternName(ledEvent.pattern));
            number(rows[4], ledEvent.durationMs); number(rows[5], ledEvent.intervalMs);
            for (int i = 0; i < 3; ++i) number(rows[6 + i], (ledEvent.custom >> (16 - 8 * i)) & 255);
            if (capabilities.rgbPin < 0) tip = "RGB unavailable";
            else if (capabilities.rgbSharesBacklight) tip = "LCD powered RGB";
            break;
        }
        case TimePage::Dashboard:
            heading = "CLOCK DASHBOARD";
            rows[count].label = "Local clock";
            settings.clockText(rows[count++].value, sizeof(rows[0].value));
            if (t.showWatch) {
                rows[count].label = "Stopwatch";
                if (time.watch.state() == TimerState::Running)
                    formatElapsed(time.watch.elapsed(monotonic), t.precision, rows[count].value, sizeof(rows[0].value));
                else word(rows[count], timerState(time.watch.state()));
                ++count;
            }
            if (t.showCountdown) {
                rows[count].label = time.timer.state() == TimerState::Running ? "> Countdown" : "Countdown";
                if (time.timer.state() == TimerState::Running || time.timer.state() == TimerState::Paused)
                    formatElapsed(time.timer.remaining(monotonic), TimePrecision::Hours, rows[count].value, sizeof(rows[0].value));
                else word(rows[count], timerState(time.timer.state()));
                ++count;
            }
            if (t.showAlarm) { rows[count].label = hasNext ? "* Next alarm" : "Next alarm"; word(rows[count++], nextText); }
            rows[count++].label = "Dashboard options";
            tip = settings.capture.claims(TabKey) ? "ENTER Options" : "TAB Clock  ENTER Options";
            break;
        case TimePage::DashboardOptions: {
            heading = "DASHBOARD OPTIONS";
            constexpr const char* names[] = {"Active stopwatch", "Countdown remaining", "Next alarm"};
            labels(names, 3);
            enabled(rows[0], t.showWatch); enabled(rows[1], t.showCountdown); enabled(rows[2], t.showAlarm);
            break;
        }
        default: return;
    }
    ui.controls(ControlPage::Time, rows, count, timeRow, message ? message : tip, heading);
}

}
