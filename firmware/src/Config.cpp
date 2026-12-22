#include "JsonFile.h"
#include "Config.h"
#include "SettingsDiagnostics.h"
#include <cctype>
#include <cerrno>
#include <ArduinoJson.h>
#ifdef MNX_HOST
#include <chrono>
#else
#include <esp_timer.h>
#endif
#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

namespace mnx {
namespace {
#ifndef MNX_CONFIG_DIR
#define MNX_CONFIG_DIR "/sd/MNEMORIX/CONFIG"
#endif
constexpr char Path[] = MNX_CONFIG_DIR "/settings.json";
constexpr char Pending[] = MNX_CONFIG_DIR "/settings.new";
constexpr char WritePending[] = MNX_CONFIG_DIR "/settings.write";
constexpr char Rollback[] = MNX_CONFIG_DIR "/settings.rollback";
constexpr char Backup[] = MNX_CONFIG_DIR "/settings.bak";

int64_t clockTicks() {
#ifdef MNX_HOST
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
#else
    return esp_timer_get_time();
#endif
}

constexpr unsigned CurrentSchema = 13;
constexpr char UsbBackup[] = MNX_CONFIG_DIR "/settings.pre13.bak";
constexpr char UsbPending[] = MNX_CONFIG_DIR "/settings.pre13.new";
constexpr char ReactorBackup[] = MNX_CONFIG_DIR "/settings.pre12.bak";
constexpr char ReactorPending[] = MNX_CONFIG_DIR "/settings.pre12.new";
constexpr char LayoutBackup[] = MNX_CONFIG_DIR "/settings.pre11.bak";
constexpr char LayoutPending[] = MNX_CONFIG_DIR "/settings.pre11.new";
constexpr char G0Backup[] = MNX_CONFIG_DIR "/settings.pre10.bak";
constexpr char G0Pending[] = MNX_CONFIG_DIR "/settings.pre10.new";
constexpr char MmxBackup[] = MNX_CONFIG_DIR "/settings.pre9.bak";
constexpr char MmxPending[] = MNX_CONFIG_DIR "/settings.pre9.new";
constexpr char StudioBackup[] = MNX_CONFIG_DIR "/settings.pre8.bak";
constexpr char StudioPending[] = MNX_CONFIG_DIR "/settings.pre8.new";
constexpr char DashboardBackup[] = MNX_CONFIG_DIR "/settings.pre7.bak";
constexpr char DashboardPending[] = MNX_CONFIG_DIR "/settings.pre7.new";
constexpr char TimeBackup[] = MNX_CONFIG_DIR "/settings.pre6.bak";
constexpr char TimePending[] = MNX_CONFIG_DIR "/settings.pre6.new";
constexpr char PreviousBackup[] = MNX_CONFIG_DIR "/settings.pre5.bak";
constexpr char PreviousPending[] = MNX_CONFIG_DIR "/settings.pre5.new";
constexpr char LegacyBackup[] = MNX_CONFIG_DIR "/settings.pre4.bak";
constexpr char LegacyPending[] = MNX_CONFIG_DIR "/settings.pre4.new";

constexpr long MaxSettingsBytes = 16384;

bool readConfig(const char* path, JsonDocument& json) {
    traceConfig(ConfigOperation::Read);
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    const auto length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    json.clear();
    JsonFileReader input{file};
    bool success = length > 0 && length <= MaxSettingsBytes && fseek(file, 0, SEEK_SET) == 0
        && !deserializeJson(json, input, DeserializationOption::NestingLimit(6));
    if (success) {
        int c;
        do { c = fgetc(file); } while (c != EOF && std::isspace(static_cast<unsigned char>(c)));
        const auto schema = json["schema"].as<unsigned>();
        success = c == EOF && !ferror(file) && json["schema"].is<unsigned>() && schema >= 1 && schema <= CurrentSchema;
    }
    const bool closed = closeChecked(file);
    if (!success || !closed) invalidSetting("file", strrchr(path, '/') + 1);
    return success && closed;
}

class Fields {
public:
    Fields(JsonVariantConst data, const char* section) : data(data), section(section) {
        if (!data.isUnbound() && !data.is<JsonObjectConst>()) invalidSetting(section, "object");
    }

    template<typename T>
    T value(const char* key, T fallback) const {
        const auto field = data[key];
        if (field.is<T>()) return field.as<T>();
        reject(key);
        return fallback;
    }

    template<typename T>
    T range(const char* key, T fallback, T min, T max) const {
        const auto field = data[key];
        if (field.is<T>()) {
            const auto v = field.as<T>();
            if (v >= min && v <= max) return v;
        }
        reject(key);
        return fallback;
    }

    uint32_t seconds(const char* key, uint32_t fallback) const {
        return range(key, fallback, uint32_t(0), MaxCustomSeconds);
    }

    unsigned number(const char* key, unsigned fallback, unsigned max, unsigned min = 0) const {
        return range(key, fallback, min, max);
    }

    JsonVariantConst operator[](const char* key) const { return data[key]; }
    void reject(const char* key) const {
        if (!data[key].isUnbound()) invalidSetting(section, key);
    }

private:
    JsonVariantConst data;
    const char* section;
};

Hotkey readLegacyKey(const Fields& fields, const char* key, uint8_t fallback) {
    const char* text = fields[key] | "";
    if (!text[0] || text[1] || text[0] < 'a' || text[0] > 'z') {
        fields.reject(key);
        return {fallback, true};
    }
    return {physicalKey(text[0]), true};
}

Hotkey readHotkey(const Fields& fields, const char* key, uint8_t fallback) {
    const Fields hotkey(fields[key], key);
    const auto id = hotkey.number("id", NoKey, 55);
    const bool fn = hotkey.value("fn", false);
    if (!assignableKey(id) || (fn && id == FnKey)) {
        fields.reject(key);
        return {fallback};
    }
    return {uint8_t(id), fn};
}

bool regularOrMissing(const char* path) {
    struct stat status = {};
    if (stat(path, &status) == 0) return S_ISREG(status.st_mode);
    return errno == ENOENT;
}

bool backupSettings(const char* source, unsigned schema) {
    traceConfig(ConfigOperation::Backup);
    const char* backup = schema < 4 ? LegacyBackup : schema == 4 ? PreviousBackup : schema == 5 ? TimeBackup
        : schema == 6 ? DashboardBackup : schema == 7 ? StudioBackup : schema == 8 ? MmxBackup
        : schema == 9 ? G0Backup : schema == 10 ? LayoutBackup : schema == 11 ? ReactorBackup : UsbBackup;
    const char* staging = schema < 4 ? LegacyPending : schema == 4 ? PreviousPending : schema == 5 ? TimePending
        : schema == 6 ? DashboardPending : schema == 7 ? StudioPending : schema == 8 ? MmxPending
        : schema == 9 ? G0Pending : schema == 10 ? LayoutPending : schema == 11 ? ReactorPending : UsbPending;
    if (exists(backup)) {
        JsonDocument saved;
        return readConfig(backup, saved) && (schema < 4 ? saved["schema"].as<unsigned>() < 4 : saved["schema"].as<unsigned>() == schema);
    }
    // A previous power cut can leave the staging copy before its atomic rename.
    if (exists(staging) && unlink(staging) != 0) return false;
    const int input = open(source, O_RDONLY);
    if (input < 0) return false;
    const int output = open(staging, O_CREAT | O_EXCL | O_WRONLY, 0666);
    if (output < 0) { close(input); return false; }
    char data[512];
    ssize_t count = 0;
    bool ok = true;
    while ((count = read(input, data, sizeof(data))) > 0) {
        if (!writeAll(output, data, count)) { ok = false; break; }
    }
    if (close(input) != 0 || count < 0) ok = false;
    traceConfig(ConfigOperation::Backup);
    if (ok) ok = fsync(output) == 0;
    if (close(output) != 0) ok = false;
    if (ok) ok = rename(staging, backup) == 0;
    if (!ok) unlink(staging);
    return ok;
}

void readExtension(const JsonDocument& json, PowerSettings& power, CaptureSettings& capture) {
    const Fields p(json["power"], "power");
    power.profile = PowerProfile(p.number("profile", unsigned(power.profile), unsigned(PowerProfile::PowerSave)));
    power.autoStandby = p.value("auto_standby", power.autoStandby);
    power.autoDim = p.value("auto_dim", power.autoDim);
    power.dimSeconds = p.seconds("dim_s", power.dimSeconds);
    power.offSeconds = p.seconds("off_s", power.offSeconds);
    power.standbySeconds = p.seconds("standby_s", power.standbySeconds);
    power.anyKeyWakes = p.value("any_key_wakes", power.anyKeyWakes);
    power.captureWakes = p.value("capture_wakes", power.captureWakes);
    power.returnToStandby = p.value("return_to_standby", power.returnToStandby);
    power.idleClock = p.value("idle_clock", power.idleClock);
    power.lowBattery = p.value("low_battery", power.lowBattery);

    const Fields q(json["quick_capture"], "quick_capture");
    capture.enabled = q.value("enabled", capture.enabled);
    capture.holdEnabled = q.value("hold_enabled", capture.holdEnabled);
    capture.toggleEnabled = q.value("toggle_enabled", capture.toggleEnabled);
    const bool legacy = json["schema"].as<unsigned>() < 4;
    const auto holdKey = legacy ? readLegacyKey(q, "hold_key", DefaultHoldKey)
        : readHotkey(q, "hold_key", DefaultHoldKey);
    const auto toggleKey = legacy ? readLegacyKey(q, "toggle_key", DefaultToggleKey)
        : readHotkey(q, "toggle_key", DefaultToggleKey);
    if (hotkeysCompatible(holdKey, toggleKey)) {
        capture.holdKey = holdKey;
        capture.toggleKey = toggleKey;
    } else {
        invalidSetting("quick_capture", "key_conflict");
        capture.holdKey = {DefaultHoldKey, legacy};
        capture.toggleKey = {DefaultToggleKey, legacy};
    }
    // Schema 4-9 did not record whether bare R had ever been reassigned.
    // Earlier Fn chords and any customized hold input stay keyboard-operated.
    if (json["schema"].as<unsigned>() < 10) {
        capture.g0Mode = capture.holdKey.id == DefaultHoldKey && !capture.holdKey.withFn
            ? G0Mode::Hold : G0Mode::Disabled;
    } else {
        capture.g0Mode = G0Mode(q.number("g0_mode", unsigned(G0Mode::Disabled), unsigned(G0Mode::Disabled)));
        capture.protection = q.value("g0_protection", true);
    }
    capture.debounceMs = q.number("debounce_ms", capture.debounceMs, 100, 5);
    capture.holdMs = q.number("hold_ms", capture.holdMs, 250);
    capture.holdLimit = q.seconds("hold_limit_s", capture.holdLimit);
    capture.toggleLimit = q.seconds("toggle_limit_s", capture.toggleLimit);
    capture.returnToStandby = q.value("return_to_standby", capture.returnToStandby);
    capture.led = q.value("led", capture.led);

    const Fields a(json["audio"], "audio");
    capture.global = Quality(a.number("global", unsigned(capture.global), 3, 1));
    capture.manual = Quality(a.number("manual", unsigned(capture.manual), 3));
    capture.hold = Quality(a.number("hold", unsigned(capture.hold), 3));
    capture.toggle = Quality(a.number("toggle", unsigned(capture.toggle), 3));

}

void readLedEvent(JsonVariantConst data, LedEventSettings& event, const char* section) {
    const Fields json(data, section);
    event.enabled = json.value("enabled", event.enabled);
    event.pattern = LedPattern(json.number("pattern", unsigned(event.pattern), unsigned(LedPattern::Off)));
    event.palette = json.number("palette", event.palette, 7);
    event.brightness = json.number("brightness", event.brightness, 255);
    event.custom = json.number("rgb", event.custom, 0xffffff);
    event.durationMs = json.number("duration_ms", event.durationMs, MaxFeedbackMs, 100);
    event.intervalMs = json.number("interval_ms", event.intervalMs, 5000, 40);
    event.flashes = json.number("flashes", event.flashes, 20, 1);
}

void readFeedback(const JsonDocument& json, unsigned schema, bool uiSound,
    RecordingSoundSettings& sounds, DisplaySettings& display, LedSettings& led) {
    const Fields l(json["led"], "led");
    led.standby = l.value("standby", led.standby);
    led.error = l.value("error", led.error);
    if (schema < 3) {
        const Fields q(json["quick_capture"], "quick_capture");
        display.wakeOnCapture = q.value("wake_display", display.wakeOnCapture);
        sounds.start = uiSound;
        sounds.stop = uiSound && (q.value("confirmation_sound", true));
        led.active.enabled = l.value("recording", led.active.enabled);
        led.saved.enabled = l.value("saved", led.saved.enabled);
        const LedPattern legacy[] = {LedPattern::Off, LedPattern::Solid, LedPattern::Slow, LedPattern::Pulse};
        led.active.pattern = legacy[l.number("mode", 1, 3)];
        led.active.palette = l.number("palette", led.active.palette, 7);
        led.active.custom = l.number("rgb", led.active.custom, 0xffffff);
        led.ambientBrightness = l.number("brightness", led.ambientBrightness, 255);
        led.active.brightness = led.start.brightness = led.saved.brightness = led.ambientBrightness;
        return;
    }
    const Fields s(json["recording_sound"], "recording_sound");
    sounds.start = s.value("start", sounds.start);
    sounds.stop = s.value("stop", sounds.stop);
    sounds.startProfile = SoundProfile(s.number("start_profile", unsigned(sounds.startProfile), 3));
    sounds.stopProfile = SoundProfile(s.number("stop_profile", unsigned(sounds.stopProfile), 3));
    sounds.volume = s.number("volume", sounds.volume, 255);

    const Fields d(json["display"], "display");
    display.hold = DisplayMode(d.number("hold", unsigned(display.hold), 3));
    display.toggle = DisplayMode(d.number("toggle", unsigned(display.toggle), 3));
    display.wakeOnCapture = d.value("wake_on_capture", display.wakeOnCapture);
    display.keepManualOn = d.value("keep_manual_on", display.keepManualOn);
    display.waveform = d.value("waveform", display.waveform);
    display.animation = d.value("animation", display.animation);
    display.fade = d.value("fade", display.fade);
    display.standbyBrightness = d.number("standby_brightness", display.standbyBrightness, 255);
    display.quickSeconds = d.seconds("quick_s", display.quickSeconds);
    display.recordSeconds = d.seconds("record_s", display.recordSeconds);
    display.savedMs = d.number("saved_ms", display.savedMs, MaxFeedbackMs);
    led.ambientBrightness = l.number("ambient_brightness", led.ambientBrightness, 255);
    readLedEvent(l["start"], led.start, "led.start");
    readLedEvent(l["active"], led.active, "led.active");
    readLedEvent(l["saved"], led.saved, "led.saved");
}

void writeExtension(JsonDocument& json, const PowerSettings& power, const CaptureSettings& capture) {
    auto p = json["power"].to<JsonObject>();
    p["profile"] = unsigned(power.profile);
    p["auto_standby"] = power.autoStandby;
    p["auto_dim"] = power.autoDim;
    p["dim_s"] = power.dimSeconds;
    p["off_s"] = power.offSeconds;
    p["standby_s"] = power.standbySeconds;
    p["any_key_wakes"] = power.anyKeyWakes;
    p["capture_wakes"] = power.captureWakes;
    p["return_to_standby"] = power.returnToStandby;
    p["idle_clock"] = power.idleClock;
    p["low_battery"] = power.lowBattery;

    auto q = json["quick_capture"].to<JsonObject>();
    q["enabled"] = capture.enabled;
    q["hold_enabled"] = capture.holdEnabled;
    q["toggle_enabled"] = capture.toggleEnabled;
    q["g0_mode"] = unsigned(capture.g0Mode);
    q["g0_protection"] = capture.protection;
    q["hold_key"]["id"] = capture.holdKey.id;
    q["hold_key"]["fn"] = capture.holdKey.withFn;
    q["toggle_key"]["id"] = capture.toggleKey.id;
    q["toggle_key"]["fn"] = capture.toggleKey.withFn;
    q["debounce_ms"] = capture.debounceMs;
    q["hold_ms"] = capture.holdMs;
    q["hold_limit_s"] = capture.holdLimit;
    q["toggle_limit_s"] = capture.toggleLimit;
    q["return_to_standby"] = capture.returnToStandby;
    q["led"] = capture.led;

    auto a = json["audio"].to<JsonObject>();
    a["global"] = unsigned(capture.global);
    a["manual"] = unsigned(capture.manual);
    a["hold"] = unsigned(capture.hold);
    a["toggle"] = unsigned(capture.toggle);

}

void writeLedEvent(JsonObject json, const LedEventSettings& event) {
    json["enabled"] = event.enabled;
    json["pattern"] = unsigned(event.pattern);
    json["palette"] = event.palette;
    json["brightness"] = event.brightness;
    json["rgb"] = event.custom;
    json["duration_ms"] = event.durationMs;
    json["interval_ms"] = event.intervalMs;
    json["flashes"] = event.flashes;
}

void writeFeedback(JsonDocument& json, const RecordingSoundSettings& sounds, const DisplaySettings& display, const LedSettings& led) {
    auto s = json["recording_sound"].to<JsonObject>();
    s["start"] = sounds.start;
    s["stop"] = sounds.stop;
    s["start_profile"] = unsigned(sounds.startProfile);
    s["stop_profile"] = unsigned(sounds.stopProfile);
    s["volume"] = sounds.volume;

    auto d = json["display"].to<JsonObject>();
    d["hold"] = unsigned(display.hold);
    d["toggle"] = unsigned(display.toggle);
    d["wake_on_capture"] = display.wakeOnCapture;
    d["keep_manual_on"] = display.keepManualOn;
    d["waveform"] = display.waveform;
    d["animation"] = display.animation;
    d["fade"] = display.fade;
    d["standby_brightness"] = display.standbyBrightness;
    d["quick_s"] = display.quickSeconds;
    d["record_s"] = display.recordSeconds;
    d["saved_ms"] = display.savedMs;

    auto l = json["led"].to<JsonObject>();
    l["standby"] = led.standby;
    l["error"] = led.error;
    l["ambient_brightness"] = led.ambientBrightness;
    writeLedEvent(l["start"].to<JsonObject>(), led.start);
    writeLedEvent(l["active"].to<JsonObject>(), led.active);
    writeLedEvent(l["saved"].to<JsonObject>(), led.saved);
}

void readTimeNotification(JsonVariantConst data, NotificationSettings& note) {
    const Fields f(data, "time_notifications");
    note.profile = TimeSound(f.number("profile", unsigned(note.profile), unsigned(TimeSound::Count) - 1));
    note.volume = f.number("volume", note.volume, 255);
    note.seconds = f.number("duration", note.seconds, 300, 1);
    note.interval = f.number("interval", note.interval, 300, 1);
    note.sound = f.value("sound", note.sound);
    note.untilDismissed = f.value("until_dismissed", note.untilDismissed);
    note.wake = f.value("wake", note.wake);
    note.screen = f.value("screen", note.screen);
    note.repeat = f.value("repeat", note.repeat);
    note.fade = f.value("fade", note.fade);
    readLedEvent(f["led"], note.led, "time.led");
}

void writeTimeNotification(JsonObject out, const NotificationSettings& note) {
    out["profile"] = unsigned(note.profile);
    out["volume"] = note.volume;
    out["duration"] = note.seconds;
    out["interval"] = note.interval;
    out["sound"] = note.sound;
    out["until_dismissed"] = note.untilDismissed;
    out["wake"] = note.wake;
    out["screen"] = note.screen;
    out["repeat"] = note.repeat;
    out["fade"] = note.fade;
    writeLedEvent(out["led"].to<JsonObject>(), note.led);
}

void readTime(const JsonDocument& json, TimeSettings& t) {
    const Fields s(json["stopwatch"], "stopwatch");
    t.precision = TimePrecision(s.number("precision", unsigned(t.precision), 3));
    const auto leds = s["led"].as<JsonArrayConst>();
    for (unsigned i = 0; i < unsigned(LapEvent::Count); ++i) readLedEvent(leds[i], t.laps[i], "stopwatch.led");
    const Fields c(json["countdown"], "countdown");
    t.countdownSeconds = c.number("seconds", t.countdownSeconds, MaxCountdownSeconds, 1);
    t.repeatCountdown = c.value("repeat", t.repeatCountdown);
    const Fields n(json["time_notifications"], "time_notifications");
    t.nextId = n.number("next_id", t.nextId, UINT32_MAX, 1);
    t.showWatch = n.value("show_watch", t.showWatch);
    t.showCountdown = n.value("show_timer", t.showCountdown);
    t.showAlarm = n.value("show_alarm", t.showAlarm);
    readTimeNotification(n["countdown"], t.countdown);
    readTimeNotification(n["alarm"], t.alarm);
    unsigned slot = 0;
    for (auto data : json["alarms"].as<JsonArrayConst>()) {
        if (slot >= AlarmCapacity) break;
        const Fields f(data, "alarm");
        Alarm alarm;
        alarm.id = f.number("id", 0, UINT32_MAX);
        if (!alarm.id) continue;
        bool duplicate = false;
        for (unsigned i = 0; i < slot; ++i) duplicate |= t.alarms[i].id == alarm.id;
        if (duplicate) { invalidSetting("alarm", "duplicate_id"); continue; }
        const char* name = f.value("name", static_cast<const char*>("Alarm"));
        for (size_t i = 0; i < sizeof(alarm.name); ++i) {
            if (i == sizeof(alarm.name) - 1 || !name[i]) { alarm.name[i] = 0; break; }
            const auto c = static_cast<unsigned char>(name[i]);
            alarm.name[i] = c >= 32 && c <= 126 ? char(c) : ' ';
        }
        alarm.hour = f.number("hour", alarm.hour, 23);
        alarm.minute = f.number("minute", alarm.minute, 59);
        alarm.repeat = AlarmRepeat(f.number("repeat", unsigned(alarm.repeat), 4));
        alarm.weekdays = f.number("weekdays", alarm.weekdays, 127);
        alarm.year = f.number("year", alarm.year, MaxYear, MinYear);
        alarm.month = f.number("month", alarm.month, 12, 1);
        alarm.day = f.number("day", alarm.day, 31, 1);
        alarm.profile = TimeSound(f.number("profile", unsigned(alarm.profile), unsigned(TimeSound::Count) - 1));
        alarm.volume = f.number("volume", alarm.volume, 255);
        alarm.seconds = f.number("seconds", alarm.seconds, 300, 1);
        alarm.snoozeMinutes = f.number("snooze_minutes", alarm.snoozeMinutes, 60, 1);
        alarm.maxSnoozes = f.number("max_snoozes", alarm.maxSnoozes, 10);
        alarm.enabled = f.value("enabled", alarm.enabled);
        alarm.sound = f.value("sound", alarm.sound);
        alarm.led = f.value("led", alarm.led);
        alarm.wake = f.value("wake", alarm.wake);
        alarm.snooze = f.value("snooze", alarm.snooze);
        if (!validAlarmDate(alarm) || (alarm.repeat == AlarmRepeat::Custom && !alarm.weekdays)) {
            alarm.enabled = false;
            alarm.day = std::min(int(alarm.day), daysInMonth(alarm.year, alarm.month));
            invalidSetting("alarm", "schedule");
        }
        t.alarms[slot++] = alarm;
    }
}

// Keep JSON construction temporaries off the frame used for SD/VFS calls.
__attribute__((noinline)) void writeTime(JsonDocument& json, const TimeSettings& t) {
    auto s = json["stopwatch"].to<JsonObject>();
    s["precision"] = unsigned(t.precision);
    auto leds = s["led"].to<JsonArray>();
    for (const auto& event : t.laps) writeLedEvent(leds.add<JsonObject>(), event);
    auto c = json["countdown"].to<JsonObject>();
    c["seconds"] = t.countdownSeconds;
    c["repeat"] = t.repeatCountdown;
    auto n = json["time_notifications"].to<JsonObject>();
    n["next_id"] = t.nextId;
    n["show_watch"] = t.showWatch; n["show_timer"] = t.showCountdown; n["show_alarm"] = t.showAlarm;
    writeTimeNotification(n["countdown"].to<JsonObject>(), t.countdown);
    writeTimeNotification(n["alarm"].to<JsonObject>(), t.alarm);
    auto alarms = json["alarms"].to<JsonArray>();
    for (const auto& alarm : t.alarms) {
        if (!alarm.id) continue;
        auto out = alarms.add<JsonObject>();
        out["id"] = alarm.id; out["name"] = alarm.name; out["hour"] = alarm.hour; out["minute"] = alarm.minute;
        out["repeat"] = unsigned(alarm.repeat); out["weekdays"] = alarm.weekdays;
        out["year"] = alarm.year; out["month"] = alarm.month; out["day"] = alarm.day;
        out["profile"] = unsigned(alarm.profile); out["volume"] = alarm.volume; out["seconds"] = alarm.seconds;
        out["snooze_minutes"] = alarm.snoozeMinutes; out["max_snoozes"] = alarm.maxSnoozes;
        out["enabled"] = alarm.enabled; out["sound"] = alarm.sound; out["led"] = alarm.led;
        out["wake"] = alarm.wake; out["snooze"] = alarm.snooze;
    }
}

void readLayout(const JsonDocument& json, menu::Layout& layout) {
    const Fields options(json["menu_layout"], "menu_layout");
    layout.carousel = options.number("mode", 0, 1) == 1;
    layout.animate = options.value("animation", true);
    layout.speed = options.number("speed_ms", 180, 250, 100);
    layout.center = options.number("center_px", 64, 64, 56);
    layout.side = options.number("side_px", 48, 48, 42);
    layout.loop = options.value("loop", true);
    layout.labels = options.value("labels", true);
    layout.indicator = options.value("indicator", true);
    layout.remember = options.value("remember", false);
    layout.last = options.number("last_id", 0, 255);
    layout.validate();
}

void writeLayout(JsonObject out, const menu::Layout& layout) {
    out["mode"] = layout.carousel ? 1 : 0;
    out["animation"] = layout.animate;
    out["speed_ms"] = layout.speed;
    out["center_px"] = layout.center;
    out["side_px"] = layout.side;
    out["loop"] = layout.loop;
    out["labels"] = layout.labels;
    out["indicator"] = layout.indicator;
    out["remember"] = layout.remember;
    out["last_id"] = layout.remember ? menu::restored(layout.last) : 0;
}

void readDashboard(const JsonDocument& json, DashboardSettings& d) {
    if (json["home_dashboard"].isUnbound()) return;
    const Fields f(json["home_dashboard"], "home_dashboard");
    d.startup = StartupDestination(f.number("startup", unsigned(d.startup), 1));
    d.wake = WakeDestination(f.number("wake", unsigned(d.wake), 2));
    d.face = WatchFace(f.number("face", unsigned(d.face), unsigned(WatchFace::Count) - 1));
    d.accent = WatchAccent(f.number("accent", unsigned(d.accent), unsigned(WatchAccent::Count) - 1));
    d.background = WatchBackground(f.number("background", unsigned(d.background), unsigned(WatchBackground::Count) - 1));
    d.customRgb = f.number("rgb", d.customRgb, 0xffffff);
    d.brightness = f.number("brightness", d.brightness, 255, MinLcdBrightness);
    d.timeout = f.number("timeout", d.timeout, MaxCustomSeconds, 1);
    d.idleDelay = f.number("idle_delay", d.idleDelay, MaxCustomSeconds, 1);
    d.widgets = f.number("widgets", d.widgets, AllDashboardWidgets);
    d.seconds = f.value("seconds", d.seconds);
    d.date = f.value("date", d.date);
    d.weekday = f.value("weekday", d.weekday);
    d.analogReadout = f.value("analog_readout", d.analogReadout);
    d.blink = f.value("blink", d.blink);
    d.fade = f.value("fade", d.fade);
    d.battery = f.value("battery", d.battery);
    d.charging = f.value("charging", d.charging);
    d.network = f.value("network", d.network);
    d.sd = f.value("sd", d.sd);
    d.quick = f.value("quick", d.quick);
    d.alwaysOn = f.value("always_on", d.alwaysOn);
    d.afterIdle = f.value("after_idle", d.afterIdle);
    d.afterRecording = f.value("after_recording", d.afterRecording);
}

__attribute__((noinline)) void writeDashboard(JsonObject out, const DashboardSettings& d) {
    out["startup"] = unsigned(d.startup); out["wake"] = unsigned(d.wake);
    out["face"] = unsigned(d.face); out["accent"] = unsigned(d.accent); out["background"] = unsigned(d.background);
    out["rgb"] = d.customRgb; out["brightness"] = d.brightness; out["timeout"] = d.timeout;
    out["idle_delay"] = d.idleDelay; out["widgets"] = d.widgets;
    out["seconds"] = d.seconds; out["date"] = d.date; out["weekday"] = d.weekday;
    out["analog_readout"] = d.analogReadout; out["blink"] = d.blink; out["fade"] = d.fade;
    out["battery"] = d.battery; out["charging"] = d.charging; out["network"] = d.network;
    out["sd"] = d.sd; out["quick"] = d.quick; out["always_on"] = d.alwaysOn;
    out["after_idle"] = d.afterIdle; out["after_recording"] = d.afterRecording;
}

__attribute__((noinline)) void readRgbStudio(const JsonDocument& json, RgbStudioSettings& studio) {
    const auto rgb = json["rgb_studio"];
    if (rgb.isUnbound()) return;
    const auto profiles = rgb["animation_profiles"].as<JsonArrayConst>();
    for (unsigned i = 0; i < unsigned(RgbProfile::Count) && i < profiles.size(); ++i) {
        const Fields f(profiles[i], "animation_profile");
        auto& p = studio.profiles[i];
        p.enabled = f.value("enabled", p.enabled);
        p.rgb = f.number("rgb", p.rgb, 0xffffff);
        p.maxMs = f.number("runtime_ms", p.maxMs, MaxRgbRuntime, 50);
        p.stepMs = f.number("step_ms", p.stepMs, 5000, 50);
        p.transitionMs = f.number("transition_ms", p.transitionMs, 5000);
        p.gapMs = f.number("gap_ms", p.gapMs, 10000);
        p.cycles = f.number("cycles", p.cycles, 100);
        p.brightness = f.number("brightness", p.brightness, 100, 1);
        p.sequence = f.number("sequence", p.sequence, RgbSequenceCapacity - 1);
        p.transition = RgbTransition(f.number("transition", unsigned(p.transition), unsigned(RgbTransition::Breathing)));
        p.direction = RgbDirection(f.number("direction", unsigned(p.direction), unsigned(RgbDirection::PingPong)));
        p.end = RgbEnd(f.number("end", unsigned(p.end), unsigned(RgbEnd::Hold)));
        p.gamma = f.value("gamma", p.gamma);
    }
    const auto sequences = rgb["custom_sequences"].as<JsonArrayConst>();
    for (unsigned i = 0; i < RgbSequenceCapacity && i < sequences.size(); ++i) {
        const auto array = sequences[i].as<JsonArrayConst>();
        if (!array.size() || array.size() > RgbColorCapacity) continue;
        RgbSequence validated;
        validated.count = 0;
        bool valid = true;
        for (auto color : array) {
            if (!color.is<uint32_t>() || !validated.insert(validated.count, color.as<uint32_t>())) { valid = false; break; }
        }
        if (valid) studio.sequences[i] = validated;
    }
    const auto events = rgb["led_event_mappings"].as<JsonArrayConst>();
    for (unsigned i = 0; i < unsigned(RgbEvent::Count) && i < events.size(); ++i) {
        const Fields f(events[i], "led_event");
        auto& event = studio.events[i];
        event.enabled = f.value("enabled", event.enabled);
        event.profile = RgbProfile(f.number("profile", unsigned(event.profile), unsigned(RgbProfile::Count) - 1));
        event.stepMs = f.number("step_ms", event.stepMs, 5000, 50);
        event.cycles = f.number("cycles", event.cycles, 100, 1);
        event.maxMs = f.number("runtime_ms", event.maxMs, 10000, 50);
        event.brightness = f.number("brightness", event.brightness, 100, 1);
    }
    const Fields ambient(rgb["ambient_light"], "ambient_light");
    auto& a = studio.ambient;
    a.profile = RgbProfile(ambient.number("profile", unsigned(a.profile), unsigned(RgbProfile::Count) - 1));
    a.maxMs = ambient.number("runtime_ms", a.maxMs, MaxAmbientRuntime, 1000);
    a.stepMs = ambient.number("step_ms", a.stepMs, 5000, 50);
    a.brightness = ambient.number("brightness", a.brightness, 100, 1);
    a.dashboard = ambient.value("dashboard", a.dashboard);
    a.stopOnActivity = ambient.value("stop_on_activity", a.stopOnActivity);
    a.resume = ambient.value("resume", a.resume);
    const Fields power(rgb["rgb_power_policy"], "rgb_power_policy");
    studio.previewBoost = power.value("preview_lcd_boost", studio.previewBoost);
    studio.eventBoost = power.value("event_lcd_boost", studio.eventBoost);
}

__attribute__((noinline)) void writeRgbStudio(JsonObject out, const RgbStudioSettings& studio) {
    auto profiles = out["animation_profiles"].to<JsonArray>();
    for (const auto& p : studio.profiles) {
        auto row = profiles.add<JsonObject>();
        row["enabled"] = p.enabled; row["rgb"] = p.rgb; row["runtime_ms"] = p.maxMs;
        row["step_ms"] = p.stepMs; row["transition_ms"] = p.transitionMs; row["gap_ms"] = p.gapMs;
        row["cycles"] = p.cycles; row["brightness"] = p.brightness; row["sequence"] = p.sequence;
        row["transition"] = unsigned(p.transition); row["direction"] = unsigned(p.direction);
        row["end"] = unsigned(p.end); row["gamma"] = p.gamma;
    }
    auto sequences = out["custom_sequences"].to<JsonArray>();
    for (const auto& seq : studio.sequences) {
        auto colors = sequences.add<JsonArray>();
        for (unsigned i = 0; i < seq.count; ++i) colors.add(seq.colors[i]);
    }
    auto events = out["led_event_mappings"].to<JsonArray>();
    for (const auto& event : studio.events) {
        auto row = events.add<JsonObject>();
        row["enabled"] = event.enabled; row["profile"] = unsigned(event.profile); row["step_ms"] = event.stepMs;
        row["cycles"] = event.cycles; row["runtime_ms"] = event.maxMs; row["brightness"] = event.brightness;
    }
    auto ambient = out["ambient_light"].to<JsonObject>();
    const auto& a = studio.ambient;
    ambient["profile"] = unsigned(a.profile); ambient["runtime_ms"] = a.maxMs; ambient["step_ms"] = a.stepMs;
    ambient["brightness"] = a.brightness; ambient["dashboard"] = a.dashboard;
    ambient["stop_on_activity"] = a.stopOnActivity; ambient["resume"] = a.resume;
    auto power = out["rgb_power_policy"].to<JsonObject>();
    power["preview_lcd_boost"] = studio.previewBoost; power["event_lcd_boost"] = studio.eventBoost;
}

} // namespace

uint64_t Config::now() const {
    return anchor ? anchor + (clockTicks() - anchorTicks) / 1000000 : 0;
}

__attribute__((noinline)) void Config::reset() { *this = Config{}; }

Config::ClockCheckpoint Config::clockCheckpoint() const {
    return {clockDisplay, anchor, anchorTicks, tlsAnchor, tlsAnchorTicks, minutesEast, source};
}

void Config::restoreClock(const ClockCheckpoint& previous) {
    clockDisplay = previous.display;
    anchor = previous.anchor;
    anchorTicks = previous.anchorTicks;
    tlsAnchor = previous.tlsAnchor;
    tlsAnchorTicks = previous.tlsAnchorTicks;
    minutesEast = previous.minutesEast;
    source = previous.source;
}

namespace {
void readBeatConfig(JsonArrayConst a,metro::Settings& c) {
    if (a.size()!=1+metro::Options+24) return;
    if (a[0].is<unsigned>() && a[0]>=20 && a[0]<=300) c.bpm=a[0];
    unsigned at=1;
    auto read=[&](uint8_t& v,unsigned max) {
        auto n=a[at++];
        if (n.is<unsigned>() && n.as<unsigned>()<=max) v=n.as<unsigned>();
    };
    for (unsigned i=0;i<metro::Options;++i) read(c.v[i],metro::limits[i]);
    for (auto& b:c.beats) read(b,2);
    for (auto& v:c.colors) read(v,9);
}
void writeBeatConfig(JsonArray a,const metro::Settings& c) {
    a.add(c.bpm);
    for(auto v:c.v) a.add(v);
    for(auto v:c.beats) a.add(v);
    for(auto v:c.colors) a.add(v);
}
}
void Config::load() {
    JsonDocument json;
    if (!readConfig(Path, json) && !readConfig(Pending, json) && !readConfig(Backup, json)
        && !readConfig(Rollback, json) && !readConfig(UsbBackup, json) && !readConfig(ReactorBackup, json) && !readConfig(LayoutBackup, json)
        && !readConfig(G0Backup, json) && !readConfig(MmxBackup, json) && !readConfig(StudioBackup, json)
        && !readConfig(DashboardBackup, json) && !readConfig(TimeBackup, json)
        && !readConfig(PreviousBackup, json) && !readConfig(LegacyBackup, json)) return;
    traceConfig(ConfigOperation::Validate);
    // Defaults are per field, including when a different card is remounted.
    reset();
    migrating = json["schema"].as<unsigned>() < CurrentSchema;
    const Fields root(json.as<JsonVariantConst>(), "settings");
    const auto minimum = json["schema"].as<unsigned>() < 3 ? 0u : unsigned(MinLcdBrightness);
    brightness = std::max(unsigned(MinLcdBrightness), root.number("brightness", brightness, 255, minimum));
    volume = root.number("volume", volume, 255);
    power.offSeconds = root.seconds("timeout", power.offSeconds);
    readExtension(json, power, capture);
    startupSound = root.value("startup_sound", startupSound);
    uiSound = root.value("interface_sounds", uiSound);
    readFeedback(json, json["schema"].as<unsigned>(), uiSound, recordingSound, display, led);
    animation = root.value("boot_animation", animation);
    const char* savedName = root.value("device_name", static_cast<const char*>(""));
    if (*savedName) {
        size_t i = 0;
        for (; i < TextMax && savedName[i]; ++i) {
            const unsigned char c = savedName[i];
            name[i] = c < 32 || c > 126 ? ' ' : c;
        }
        name[i] = 0;
    }
    const auto saved = root.value("last_clock_utc", uint64_t(0));
    minutesEast = root.range("utc_offset_minutes", 0, -840, 840);
    const Fields clock(json["clock_display"], "clock_display");
    clockDisplay.date = DateFormat(clock.number("date", unsigned(DateFormat::Iso), unsigned(DateFormat::Count) - 1));
    clockDisplay.time = TimeFormat(clock.number("time", 0, unsigned(TimeFormat::Count) - 1));
    clockDisplay.style = ClockStyle(clock.number("style", 0, unsigned(ClockStyle::Count) - 1));
    clockDisplay.clock = clock.value("clock", true);
    clockDisplay.battery = clock.value("battery", true);
    clockDisplay.storage = clock.value("storage", true);
    clockDisplay.power = clock.value("power", true);
    clockDisplay.quality = clock.value("quality", true);
    const Fields monitor(json["battery_monitor"], "battery_monitor");
    battery.percentage = monitor.value("percentage", true);
    battery.indicator = monitor.value("indicator", true);
    battery.animation = monitor.value("animation", true);
    battery.voltage = monitor.value("voltage", false);
    battery.warning = monitor.value("warning", true);
    battery.estimate = monitor.value("experimental_estimation", false);
    readTime(json, time);
    if (json["schema"].as<unsigned>() < 7) {
        dashboard.widgets = (time.showWatch ? WatchWidget : 0) | (time.showCountdown ? CountdownWidget : 0)
            | (time.showAlarm ? AlarmWidget : 0) | PendingWidget;
    }
    if (json["schema"].as<unsigned>() >= 11) readLayout(json, menuLayout);
    const auto book=json["metronome"].as<JsonObjectConst>();
    readBeatConfig(book["current"],metronome.current);
    for (unsigned i=0;i<metro::Slots;++i) {
        auto slot=book["slots"][i];
        const char* name=slot["name"] | "";
        auto& preset=metronome.slots[i];
        if (!*name || strlen(name)>=sizeof(preset.name) || slot["cfg"].size()!=1+metro::Options+24) continue;
        strcpy(preset.name,name);
        readBeatConfig(slot["cfg"],preset.cfg);
    }
    const auto editor=json["notes"].as<JsonObjectConst>();
    for (int i=0;i<notes::Options;++i) {
        auto v=editor["options"][i];
        if (v.is<uint8_t>() && v.as<uint8_t>()<notes::Choices[i]) notePrefs.value[i]=v.as<uint8_t>();
    }
    const char* recent=editor["recent"] | "";
    if (strlen(recent)<sizeof(notePrefs.recent)) strcpy(notePrefs.recent,recent);
    if (editor["cursor"].is<unsigned>() && editor["cursor"].as<unsigned>()<=notes::Limit)
        notePrefs.cursor=editor["cursor"].as<unsigned>();
    fullUsb = !migrating && json["usb_full"].is<bool>() && json["usb_full"].as<bool>();
    if (json["schema"].as<unsigned>() >= 12) {
        const Fields audio(json["audio_reactor"], "audio_reactor");
        for (unsigned i=0; i<reactor::Count; ++i) {
            const auto& f = reactor::option(i);
            const unsigned v = audio.number(f.key, f.initial, f.max, f.min);
            if ((v-f.min) % f.step) audio.reject(f.key);
            else reactorPrefs.data[i] = v;
        }
    }
    readDashboard(json, dashboard);
    readRgbStudio(json, rgbStudio);
    const Fields m(json["mmx"], "mmx");
    const auto* ssid = m.value("ssid", static_cast<const char*>(mmx.ssid));
    if (ssid != mmx.ssid && mmxSsid(ssid)) strcpy(mmx.ssid, ssid);
    const auto* ip = m.value("ip", static_cast<const char*>(""));
    mmxLocalAddress(ip, mmx.ip);
    mmx.channel = m.number("channel", mmx.channel, 11, 1);
    mmx.clients = m.number("clients", mmx.clients, 4, 1);
    mmx.idleSeconds = m.number("idle_seconds", mmx.idleSeconds, 3600, 30);
    mmx.leaseMinutes = m.number("lease_minutes", mmx.leaseMinutes, 120, 5);
    mmx.memories = m.value("memories", mmx.memories);
    mmx.downloads = m.value("downloads", mmx.downloads);
    mmx.standby = m.value("standby", mmx.standby);
    mmx.stopOnExit = m.value("stop_on_exit", mmx.stopOnExit);
    mmx.restoreWifi = m.value("restore_wifi", mmx.restoreWifi);
    mmx.lowBattery = m.value("low_battery", mmx.lowBattery);
    anchor = saved >= FirstEpoch - 50400 && saved < EndEpoch + 50400 ? saved : 0;
    anchorTicks = clockTicks();
    if (saved && !clockKnown()) {
        anchor = 0;
        root.reject("last_clock_utc");
    }
    traceConfig(ConfigOperation::Done);
}

bool Config::save() const {
    // Preserve the actual legacy bytes before opening settings.new for replacement.
    const char* previousPath = nullptr;
    for (const char* path : {Path, Pending, Backup, Rollback}) {
        JsonDocument previous;
        if (!readConfig(path, previous)) continue;
        const auto schema = previous["schema"].as<unsigned>();
        if (schema < CurrentSchema && !backupSettings(path, schema)) return false;
        previousPath = path;
        break;
    }
    JsonDocument json;
    json["schema"] = CurrentSchema;
    json["usb_full"] = fullUsb;
    auto book=json["metronome"].to<JsonObject>();
    writeBeatConfig(book["current"].to<JsonArray>(),metronome.current);
    auto slots=book["slots"].to<JsonArray>();
    for(const auto& preset:metronome.slots) {
        auto slot=slots.add<JsonObject>();
        if (*preset.name) {
            slot["name"]=preset.name;
            writeBeatConfig(slot["cfg"].to<JsonArray>(),preset.cfg);
        }
    }
    auto editor=json["notes"].to<JsonObject>();
    auto options=editor["options"].to<JsonArray>();
    for (auto v:notePrefs.value) options.add(v);
    editor["recent"]=notePrefs.recent;
    editor["cursor"]=notePrefs.cursor;
    json["brightness"] = brightness;
    json["volume"] = volume;
    json["timeout"] = power.offSeconds; // Legacy display timeout field.
    writeExtension(json, power, capture);
    writeFeedback(json, recordingSound, display, led);
    json["startup_sound"] = startupSound;
    json["interface_sounds"] = uiSound;
    json["boot_animation"] = animation;
    json["device_name"] = name;
    json["last_clock_utc"] = now();
    json["utc_offset_minutes"] = minutesEast;
    auto clock = json["clock_display"].to<JsonObject>();
    clock["date"] = unsigned(clockDisplay.date);
    clock["time"] = unsigned(clockDisplay.time);
    clock["style"] = unsigned(clockDisplay.style);
    clock["clock"] = clockDisplay.clock;
    clock["battery"] = clockDisplay.battery;
    clock["storage"] = clockDisplay.storage;
    clock["power"] = clockDisplay.power;
    clock["quality"] = clockDisplay.quality;
    auto monitor = json["battery_monitor"].to<JsonObject>();
    monitor["percentage"] = battery.percentage;
    monitor["indicator"] = battery.indicator;
    monitor["animation"] = battery.animation;
    monitor["voltage"] = battery.voltage;
    monitor["warning"] = battery.warning;
    monitor["experimental_estimation"] = battery.estimate;
    writeTime(json, time);
    writeLayout(json["menu_layout"].to<JsonObject>(), menuLayout);
    auto reactive = json["audio_reactor"].to<JsonObject>();
    for (unsigned i=0; i<reactor::Count; ++i) reactive[reactor::option(i).key] = reactorPrefs[i];
    writeDashboard(json["home_dashboard"].to<JsonObject>(), dashboard);
    writeRgbStudio(json["rgb_studio"].to<JsonObject>(), rgbStudio);
    auto media = json["mmx"].to<JsonObject>();
    char mmxIp[16];
    mmxIpText(mmx.ip, mmxIp, sizeof(mmxIp));
    media["ssid"] = mmx.ssid;
    media["ip"] = JsonString(mmxIp);
    media["channel"] = mmx.channel;
    media["clients"] = mmx.clients;
    media["idle_seconds"] = mmx.idleSeconds;
    media["lease_minutes"] = mmx.leaseMinutes;
    media["memories"] = mmx.memories;
    media["downloads"] = mmx.downloads;
    media["standby"] = mmx.standby;
    media["stop_on_exit"] = mmx.stopOnExit;
    media["restore_wifi"] = mmx.restoreWifi;
    media["low_battery"] = mmx.lowBattery;
    const auto expected = measureJson(json);
    if (json.overflowed() || !expected || expected > MaxSettingsBytes) return false;
    traceConfig(ConfigOperation::Write);
    const char* rollback = previousPath == Path || previousPath == Rollback ? Backup : Rollback;
    if (!regularOrMissing(Path) || !regularOrMissing(WritePending) || !regularOrMissing(rollback)) {
        invalidSetting("file", "path_conflict");
        return false;
    }
    FILE* file = fopen(WritePending, "wb");
    if (!file) return false;
    JsonFileWriter output{file};
    const bool written = serializeJson(json, output) == expected && !ferror(file);
    traceConfig(ConfigOperation::Sync);
    const bool synced = written && syncFile(file);
    const bool closed = closeChecked(file);
    if (!synced || !closed) {
        unlink(WritePending);
        return false;
    }
    traceConfig(ConfigOperation::Publish);
    const bool saved = replaceFile(Path, WritePending, rollback);
    if (saved) migrating = false;
    return saved;
}

bool Config::setClock(const char* date) {
    constexpr char shape[] = "####-##-## ##:## +####";
    if (strlen(date) != sizeof(shape) - 1) return false;
    for (size_t i = 0; i < sizeof(shape) - 1; ++i) {
        if (shape[i] == '#' ? date[i] < '0' || date[i] > '9'
            : shape[i] == '+' ? date[i] != '+' && date[i] != '-' : date[i] != shape[i]) return false;
    }
    const auto pair = [&](int i) { return (date[i] - '0') * 10 + date[i + 1] - '0'; };
    DateTime dateTime;
    dateTime.year = pair(0) * 100 + pair(2);
    dateTime.month = pair(5);
    dateTime.day = pair(8);
    dateTime.hour = pair(11);
    dateTime.minute = pair(14);
    const int hours = pair(18), minutes = pair(20);
    if (minutes > 59 || hours > 14 || (hours == 14 && minutes)) return false;
    dateTime.offset = (hours * 60 + minutes) * (date[17] == '-' ? -1 : 1);
    return setClock(dateTime);
}

bool Config::setClock(const DateTime& date) {
    int64_t utc;
    if (!toUtc(date, utc)) return false;
    anchor = utc;
    anchorTicks = clockTicks();
    minutesEast = date.offset;
    source = phone::Source::Manual;
    tlsAnchor = utc;
    tlsAnchorTicks = anchorTicks;
    return true;
}

bool Config::setNetworkClock(int64_t utc) {
    return setSample(utc,minutesEast,phone::Source::Ntp);
}

bool Config::setSample(int64_t utc, int offset, phone::Source origin) {
    DateTime valid;
    if (!fromUtc(utc, offset, valid) || valid.year < MinYear || valid.year > MaxYear) return false;
    anchor = utc;
    minutesEast = offset;
    anchorTicks = clockTicks();
    source = origin; // Only explicit setClock can establish a TLS anchor.
    return true;
}

int64_t Config::tlsTime() const {
    return tlsAnchor ? tlsAnchor + (clockTicks() - tlsAnchorTicks) / 1000000 : 0;
}

bool Config::clockKnown() const {
    const auto current = now();
    if (current < FirstEpoch - 50400 || current >= EndEpoch + 50400) return false;
    const auto local = int64_t(current) + int64_t(minutesEast) * 60;
    return local >= FirstEpoch && local < EndEpoch;
}

WallTime Config::wallTime() const {
    WallTime wall;
    wall.utc = now();
    wall.offset = minutesEast;
    wall.reliable = clockKnown() && !clockEstimated();
    return wall;
}

DateTime Config::dateTime() const {
    DateTime date;
    date.offset = minutesEast;
    if (clockKnown()) fromUtc(now(), minutesEast, date);
    return date;
}

ClockAccuracy Config::dashboardClock(DateTime& date, uint16_t& subsecond) const {
    subsecond = 0;
    if (!anchor) return ClockAccuracy::Unknown;
    const auto ticks = clockTicks() - anchorTicks;
    if (!fromUtc(anchor + ticks / 1000000, minutesEast, date)) return ClockAccuracy::Unknown;
    subsecond = ticks / 1000 % 1000;
    return networkClock() ? ClockAccuracy::Network : clockEstimated() ? ClockAccuracy::Estimated : ClockAccuracy::Set;
}

ClockStamp Config::stamp() const {
    ClockStamp result;
    DateTime utc;
    if (clockKnown() && fromUtc(now(), 0, utc)) {
        snprintf(result.utc, sizeof(result.utc), "%04u-%02u-%02uT%02u:%02u:%02uZ",
            unsigned(utc.year), unsigned(utc.month), unsigned(utc.day), unsigned(utc.hour),
            unsigned(utc.minute), unsigned(utc.second));
        formatOffset(minutesEast, result.zone, sizeof(result.zone));
        result.quality = networkClock() ? "network" : source == phone::Source::Phone ? "ble_cts"
            : source == phone::Source::Internal ? "internal" : clockEstimated() ? "estimated" : "manual";
    }
    return result;
}

void Config::statusClock(char* output, size_t size) const {
    if (!clockDisplay.clock) snprintf(output, size, "%s", "");
    else if (!clockKnown()) snprintf(output, size, "--:-- ?");
    else formatStatus(dateTime(), clockDisplay, clockEstimated(), output, size);
}

void Config::clockText(char* output, size_t size) const {
    if (!clockKnown()) { snprintf(output, size, "Unknown"); return; }
    const auto date = dateTime();
    char day[16], time[12];
    formatDate(date, clockDisplay.date, day, sizeof(day));
    formatClock(date, clockDisplay.time, time, sizeof(time));
    snprintf(output, size, "%s %s%s", day, time, clockEstimated() ? " ~" : "");
}

}
