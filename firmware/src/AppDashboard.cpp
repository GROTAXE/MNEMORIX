#include "App.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>

namespace mnx {
namespace {
constexpr uint32_t TimeoutPresets[] = {5, 10, 15, 30, 60, 120, 300, 600};
constexpr const char* HomeRows[] = {"Startup & wake", "Watch face & colors", "System indicators", "Clock power",
    "Time Control widgets", "Preview watch face", "Save changes", "Cancel"};
constexpr const char* DestinationRows[] = {"Startup destination", "Wake destination"};
constexpr const char* AppearanceRows[] = {"Watch face", "Accent color", "Background", "Show seconds", "Show date", "Show weekday",
    "Analog digital readout", "Blink colon", "Fade transitions", "Custom RGB"};
constexpr const char* IndicatorRows[] = {"Show battery", "Show charging status", "Show network", "Show SD status", "Show Quick Capture"};
constexpr const char* PowerRows[] = {"Clock brightness", "Clock timeout", "Always on clock", "Custom timeout", "Return after idle",
    "Idle return delay", "Custom idle delay", "Return after recording"};
constexpr const char* WidgetRows[] = {"Active countdown", "Running stopwatch", "Next alarm", "Pending notification"};
constexpr const char* WakeNames[] = {"Previous screen", "Clock Dashboard", "Main menu"};
constexpr uint8_t WidgetFlags[] = {CountdownWidget, WatchWidget, AlarmWidget, PendingWidget};

template <size_t N> constexpr int count(const char* const (&)[N]) { return N; }
int cycle(int index, int delta, int size) { return (index + delta + size) % size; }
void value(ControlRow& row, const char* text) { snprintf(row.value, sizeof(row.value), "%s", text); }
void flag(ControlRow& row, bool active) { value(row, active ? "ON" : "OFF"); }
void seconds(ControlRow& row, uint32_t value) {
    if (value % 60) snprintf(row.value, sizeof(row.value), "%lu SEC", (unsigned long)value);
    else snprintf(row.value, sizeof(row.value), "%lu MIN", (unsigned long)value / 60);
}
void stepTimeout(uint32_t& current, int direction) {
    constexpr int size = sizeof(TimeoutPresets) / sizeof(*TimeoutPresets);
    const auto* first = TimeoutPresets;
    const auto* last = first + size;
    const auto* found = std::lower_bound(first, last, current);
    const auto index = found - first;
    const bool exact = found != last && *found == current;
    current = TimeoutPresets[cycle(index % size, exact || direction < 0 ? direction : 0, size)];
}
}

void App::openClock(Screen back, int field) {
    clockReturn = back;
    clockDraft = settings.dateTime();
    displayDraft = settings.clockDisplay;
    clockChanged = false;
    clockField = field;
    show(Screen::Clock);
}

void App::openStartup() {
    if (settings.menuLayout.remember) tile = menu::restored(settings.menuLayout.last);
    show(settings.dashboard.startup == StartupDestination::Dashboard ? Screen::Dashboard : Screen::Home);
    emitRgb(RgbEvent::Startup, millis());
}

void App::openDashboardSettings() {
    dashboardDraft = settings.dashboard;
    openDashboardPanel(DashboardPanel::Home);
}

void App::openDashboardPanel(DashboardPanel page, int row) {
    if (dashboardTyping()) dashboardEntry[0] = 0;
    dashboardPanel = page;
    dashboardRow = row;
    show(Screen::DashboardSettings);
}

bool App::dashboardTyping() const {
    return screen == Screen::DashboardSettings && (dashboardPanel == DashboardPanel::Rgb
        || dashboardPanel == DashboardPanel::Timeout || dashboardPanel == DashboardPanel::IdleDelay);
}

bool App::dashboardVisible() const {
    return !alertOverlay && (screen == Screen::Dashboard || screen == Screen::DashboardPreview);
}

bool App::guardedWake() const {
    if (screen==Screen::Notes || screen==Screen::Radio || screen==Screen::RadioTransition || screen==Screen::Metronome) return true;
    return (screen == Screen::Mmx && mmxPage == MmxPage::Edit) || alertOverlay || session || recovering || timeEditing() || networkEditing() || rgbEditing()
        || screen == Screen::Boot || screen == Screen::Player || screen == Screen::Clock
        || screen == Screen::Edit || screen == Screen::Confirm || screen == Screen::Error
        || screen == Screen::Assign || screen == Screen::Brightness || screen == Screen::DashboardSettings
        || screen == Screen::DashboardPreview || screen == Screen::MenuPreview
        || (screen == Screen::Controls && (control == ControlPage::MenuLayout || control == ControlPage::Carousel)) || ledTesting || displayPreview;
}

void App::wakeDashboard(const Key& key, uint32_t now) {
    power.wake(now);
    wakeRelease.consume(key.physical.held);
    if (!guardedWake()) {
        switch (settings.dashboard.wake) {
            case WakeDestination::Dashboard: show(Screen::Dashboard); break;
            case WakeDestination::Menu:
                if (!settings.menuLayout.remember) tile = 0;
                show(Screen::Home);
                break;
            case WakeDestination::Previous: break;
        }
        if (screen == Screen::Dashboard && battery.status().critical) { tile = 0; show(Screen::Home); }
    }
    if (screen == Screen::Dashboard) dashboardEntered = now;
    emitRgb(RgbEvent::Wake, now);
    dirty = true;
}

void App::handleDashboard(const Key& key) {
    if (screen == Screen::DashboardPreview) {
        openDashboardPanel(DashboardPanel::Home, 5);
    } else if (key.back && (key.physical.fresh & keyBit(0))) {
        return; // Esc ends at the selected watch face. Other keys open the menu.
    } else if (key.tab && !settings.clockKnown()) {
        openClock(Screen::Dashboard);
    } else {
        show(Screen::Home);
    }
    wakeRelease.consume(key.physical.held);
}

void App::returnDashboardOnIdle(uint32_t now) {
    if (!settings.dashboard.afterIdle || guardedWake() || power.inhibited() || power.dark() || battery.status().critical
        || power.idleSeconds(now) < settings.dashboard.idleDelay) return;
    if (screen == Screen::Home || screen == Screen::Library || screen == Screen::Note
        || (screen == Screen::About && !aboutFromSettings)) {
        power.wake(now);
        show(Screen::Dashboard);
    }
}

void App::handleDashboardSettings(const Key& key) {
    auto& d = dashboardDraft;
    const auto goBack = [&]() {
        if (dashboardTyping()) openDashboardPanel(dashboardEditReturn, dashboardEditRow);
        else if (dashboardPanel == DashboardPanel::Home) show(Screen::Settings);
        else openDashboardPanel(DashboardPanel::Home, int(dashboardPanel) - 1);
    };
    if (key.back) { goBack(); return; }
    const auto scroll = [&](int size) { if (key.y) { dashboardRow = cycle(dashboardRow, key.y, size); message = nullptr; } };
    const auto enterEditor = [&](DashboardPanel editor, uint32_t current) {
        dashboardEditReturn = dashboardPanel;
        dashboardEditRow = dashboardRow;
        dashboardCancel = false;
        openDashboardPanel(editor);
        snprintf(dashboardEntry, sizeof(dashboardEntry), editor == DashboardPanel::Rgb ? "%06lX" : "%lu", (unsigned long)current);
    };
    const auto x = key.x;
    const bool select = key.enter || x;
    switch (dashboardPanel) {
        case DashboardPanel::Home:
            scroll(count(HomeRows));
            if (!key.enter) return;
            if (dashboardRow < 5) openDashboardPanel(DashboardPanel(dashboardRow + 1));
            else if (dashboardRow == 5) { show(Screen::DashboardPreview); wakeRelease.consume(key.physical.held); }
            else if (dashboardRow == 6) {
                const auto previous = settings.dashboard;
                settings.dashboard = d;
                if (persist()) { show(Screen::Settings); message = "Dashboard saved"; }
                else settings.dashboard = previous;
            } else show(Screen::Settings);
            return;
        case DashboardPanel::Destinations:
            scroll(count(DestinationRows));
            if (select && dashboardRow == 0) d.startup = d.startup == StartupDestination::Menu ? StartupDestination::Dashboard : StartupDestination::Menu;
            if (select && dashboardRow == 1) d.wake = WakeDestination(cycle(unsigned(d.wake), x ? x : 1, 3));
            return;
        case DashboardPanel::Appearance: {
            scroll(count(AppearanceRows));
            if (!select) return;
            const int direction = x ? x : 1;
            switch (dashboardRow) {
                case 0: d.face = WatchFace(cycle(unsigned(d.face), direction, unsigned(WatchFace::Count))); break;
                case 1: d.accent = WatchAccent(cycle(unsigned(d.accent), direction, unsigned(WatchAccent::Count))); break;
                case 2: d.background = WatchBackground(cycle(unsigned(d.background), direction, unsigned(WatchBackground::Count))); break;
                case 3: d.seconds = !d.seconds; break;
                case 4: d.date = !d.date; break;
                case 5: d.weekday = !d.weekday; break;
                case 6: d.analogReadout = !d.analogReadout; break;
                case 7: d.blink = !d.blink; break;
                case 8: d.fade = !d.fade; break;
                case 9: if (key.enter) enterEditor(DashboardPanel::Rgb, d.customRgb); break;
            }
            return;
        }
        case DashboardPanel::Indicators: {
            scroll(count(IndicatorRows));
            bool* fields[] = {&d.battery, &d.charging, &d.network, &d.sd, &d.quick};
            if (select) *fields[dashboardRow] = !*fields[dashboardRow];
            return;
        }
        case DashboardPanel::Power:
            scroll(count(PowerRows));
            if (!select) return;
            switch (dashboardRow) {
                case 0: if (x) d.brightness = constrain(int(d.brightness) + x * 8, MinLcdBrightness, 255); break;
                case 1: if (x) { stepTimeout(d.timeout, x); d.alwaysOn = false; } break;
                case 2: d.alwaysOn = !d.alwaysOn; break;
                case 3: if (key.enter) enterEditor(DashboardPanel::Timeout, d.timeout); break;
                case 4: d.afterIdle = !d.afterIdle; break;
                case 5: if (x) stepTimeout(d.idleDelay, x); break;
                case 6: if (key.enter) enterEditor(DashboardPanel::IdleDelay, d.idleDelay); break;
                case 7: d.afterRecording = !d.afterRecording; break;
            }
            return;
        case DashboardPanel::Widgets:
            scroll(count(WidgetRows));
            if (select) d.widgets ^= WidgetFlags[dashboardRow];
            return;
        case DashboardPanel::Rgb: case DashboardPanel::Timeout: case DashboardPanel::IdleDelay: {
            const auto used = strlen(dashboardEntry);
            const bool rgb = dashboardPanel == DashboardPanel::Rgb;
            if (key.tab) { dashboardCancel = !dashboardCancel; return; }
            if (key.enter) {
                if (dashboardCancel) { goBack(); return; }
                errno = 0;
                char* end = nullptr;
                const auto parsed = strtoul(dashboardEntry, &end, rgb ? 16 : 10);
                if (errno || *end || !used || (rgb ? used != 6 || parsed > 0xffffff : !parsed || parsed > MaxCustomSeconds)) {
                    message = rgb ? "Enter 6 hex digits" : "Enter 1 to 86400 seconds";
                    return;
                }
                if (rgb) { d.customRgb = parsed; d.accent = WatchAccent::Custom; }
                else if (dashboardPanel == DashboardPanel::Timeout) { d.timeout = parsed; d.alwaysOn = false; }
                else d.idleDelay = parsed;
                goBack();
            } else if (key.erase && used) { dashboardEntry[used - 1] = 0; message = nullptr; }
            else if (used < (rgb ? 6u : 5u) && ((key.text >= '0' && key.text <= '9')
                    || (rgb && ((key.text >= 'A' && key.text <= 'F') || (key.text >= 'a' && key.text <= 'f'))))) {
                dashboardEntry[used] = key.text; dashboardEntry[used + 1] = 0; message = nullptr;
            }
            return;
        }
    }
}

void App::drawDashboardSettings() {
    if (dashboardTyping()) {
        const bool rgb = dashboardPanel == DashboardPanel::Rgb;
        ui.editor(rgb ? "CUSTOM ACCENT" : "CUSTOM TIMEOUT", dashboardEntry,
            rgb ? "Six RGB hex digits" : "Enter seconds", message, dashboardCancel);
        return;
    }
    const auto& d = dashboardDraft;
    int used = 0;
    ControlRow rows[10];
    const char* heading = "HOME SCREEN & CLOCK";
    const char* tip = "ENTER Open";
    const auto labels = [&](const char* const* names, int size) {
        used = size;
        for (int i = 0; i < used; ++i) rows[i].label = names[i];
    };
    switch (dashboardPanel) {
        case DashboardPanel::Home:
            labels(HomeRows, count(HomeRows));
            value(rows[1], watchFaceName(d.face));
            break;
        case DashboardPanel::Destinations:
            heading = "STARTUP & WAKE";
            labels(DestinationRows, count(DestinationRows));
            value(rows[0], d.startup == StartupDestination::Menu ? "Main menu" : "Clock Dashboard");
            value(rows[1], WakeNames[unsigned(d.wake)]);
            tip = "< > Change";
            break;
        case DashboardPanel::Appearance:
            heading = "WATCH FACE";
            labels(AppearanceRows, count(AppearanceRows));
            value(rows[0], watchFaceName(d.face)); value(rows[1], watchAccentName(d.accent));
            value(rows[2], watchBackgroundName(d.background)); flag(rows[3], d.seconds); flag(rows[4], d.date);
            flag(rows[5], d.weekday); flag(rows[6], d.analogReadout); flag(rows[7], d.blink); flag(rows[8], d.fade);
            snprintf(rows[9].value, sizeof(rows[9].value), "%06lX", (unsigned long)d.customRgb);
            rows[1].swatch = dashboardAccent(d);
            tip = "< > Adjust  ENTER Select";
            break;
        case DashboardPanel::Indicators:
            heading = "SYSTEM INDICATORS";
            labels(IndicatorRows, count(IndicatorRows));
            flag(rows[0], d.battery); flag(rows[1], d.charging); flag(rows[2], d.network);
            flag(rows[3], d.sd); flag(rows[4], d.quick);
            tip = "ENTER Toggle";
            break;
        case DashboardPanel::Power:
            heading = "CLOCK POWER";
            labels(PowerRows, count(PowerRows));
            snprintf(rows[0].value, sizeof(rows[0].value), "%u%%", (unsigned(d.brightness) * 100 + 127) / 255);
            if (d.alwaysOn) value(rows[1], "ALWAYS ON"); else seconds(rows[1], d.timeout);
            flag(rows[2], d.alwaysOn); flag(rows[4], d.afterIdle); seconds(rows[5], d.idleDelay); flag(rows[7], d.afterRecording);
            tip = "< > Adjust  ENTER Select";
            break;
        case DashboardPanel::Widgets:
            heading = "TIME CONTROL WIDGETS";
            labels(WidgetRows, count(WidgetRows));
            for (int i = 0; i < used; ++i) flag(rows[i], d.widgets & WidgetFlags[i]);
            tip = "CYBER FACE   ENTER Toggle";
            break;
        default: return;
    }
    ui.controls(ControlPage::Dashboard, rows, used, dashboardRow, message ? message : tip, heading);
}

void App::drawDashboard(bool redraw) {
    const bool preview = screen == Screen::DashboardPreview;
    const auto& prefs = preview ? dashboardDraft : settings.dashboard;
    const auto now = millis();
    const bool moving = prefs.fade && (now - dashboardEntered < 360 || (prefs.face == WatchFace::AnalogClassic && prefs.seconds));
    if (!redraw && now - dashboardRefresh < (moving ? 85u : 200u)) return;
    dashboardRefresh = now;
    DashboardView view;
    DateTime local;
    uint16_t subsecond;
    const auto accuracy = settings.dashboardClock(local, subsecond);
    view.clock = dashboardTime(local, accuracy, settings.clockDisplay, prefs, prefs.fade ? subsecond : 0);
    view.entrance = prefs.fade ? std::min<uint32_t>(24, (now - dashboardEntered) / 15) : 24;
    if (prefs.battery) {
        BatterySettings monitor = settings.battery;
        monitor.percentage = monitor.indicator = true;
        monitor.voltage = false;
        view.battery = batteryIndicator(battery.status(), monitor, prefs.charging, now);
        if (!prefs.charging && (view.battery.glyph == BatteryGlyph::Bolt || view.battery.glyph == BatteryGlyph::EstimatedBolt
            || view.battery.glyph == BatteryGlyph::Plug || view.battery.glyph == BatteryGlyph::Full)) view.battery.glyph = BatteryGlyph::Plain;
    }
    if (prefs.sd) { view.card = storage.ready() && !recovering; view.cardFree = view.card ? space.free : 0; }
    if (prefs.network) {
        view.wifi = netStatus.state;
        view.trusted = networkAvailability(netSettings, netStatus).trusted;
        view.wifiBars = netStatus.rssi >= -55 ? 4 : netStatus.rssi >= -67 ? 3 : netStatus.rssi >= -78 ? 2 : 1;
    }
    if (prefs.quick) view.quick = !preview && quickAllowed() && settings.capture.enabled
        && (settings.capture.holdEnabled || settings.capture.toggleEnabled) && storage.ready()
        && (!settings.power.lowBattery || !battery.status().critical);
    if (prefs.face == WatchFace::CyberDashboard) {
        const auto monotonic = timeMillis();
        if ((prefs.widgets & CountdownWidget) && time.timer.state() == TimerState::Running)
            formatElapsed(((time.timer.remaining(monotonic) + 999) / 1000) * 1000,
                TimePrecision::Hours, view.countdown, sizeof(view.countdown));
        if ((prefs.widgets & WatchWidget) && time.watch.state() == TimerState::Running)
            formatElapsed(time.watch.elapsed(monotonic), TimePrecision::Hours, view.stopwatch, sizeof(view.stopwatch));
        if (prefs.widgets & AlarmWidget) {
            const auto wall = settings.wallTime();
            const auto alarm = time.nextAlarm(wall, settings.time);
            if (alarm && fromUtc(alarm, wall.offset, local))
                snprintf(view.alarm, sizeof(view.alarm), "%s %02u:%02u", weekdayName(weekday(local)), unsigned(local.hour), unsigned(local.minute));
        }
        view.pending = (prefs.widgets & PendingWidget) && (time.pending() || time.alert().kind != AlertKind::None);
    }
    const uint8_t changed = redraw ? uint8_t(FullDashboard) : dashboardChanges(prefs, previousDashboard, view);
    if (changed) {
        previousDashboard = view;
        ui.dashboard(view, prefs, changed, redraw, preview);
    }
}

}
