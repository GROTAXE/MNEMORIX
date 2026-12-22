#include "Ui.h"
#include "UsbAudio.h"
#include "MmxConnect.h"
#include <esp_ota_ops.h>
#include <algorithm>
#include <cmath>

namespace mnx {
namespace {

constexpr uint16_t rgb(uint32_t c) {
    return ((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x1F);
}

constexpr auto Void = rgb(0x080B14), Scan = rgb(0x0B101D), Tile = rgb(0x111A29);
constexpr auto Line = rgb(0x26394D), Cyan = rgb(0x00E5CC), Pink = rgb(0xFF318C);
constexpr auto Amber = rgb(0xFFBF40), Green = rgb(0x67F58B), Red = rgb(0xFF394F);
constexpr auto Slate = rgb(0x8195A9), White = rgb(0xE5EFF5), Violet = rgb(0xBAA3FF);
constexpr auto Selected = rgb(0x102F34), RedTile = rgb(0x281523);
constexpr const char* Settings[] = {"Display & Interface", "Date & Time", "Quick Capture", "Audio Quality",
    "Sound Feedback", "LED & Indicators", "Power Management", "Storage & Recovery", "Device Settings", "About", "Home Screen & Clock", "Time Utilities", "MMX CONNECT"};
static_assert(sizeof(Settings) / sizeof(*Settings) == SettingCount, "Settings count");

constexpr uint8_t SettingsIcons[][7] = {
    {0x3e, 0x22, 0x2a, 0x22, 0x3e, 0x08, 0x1c}, // Display
    {0x1c, 0x22, 0x49, 0x49, 0x45, 0x22, 0x1c}, // Clock
    {0x0c, 0x18, 0x30, 0x3e, 0x0c, 0x18, 0x30}, // Quick Capture
    {0x00, 0x02, 0x12, 0x16, 0x56, 0x56, 0x56}, // Quality
    {0x08, 0x1a, 0x6a, 0x6a, 0x6a, 0x1a, 0x08}, // Speaker
    {0x08, 0x2a, 0x1c, 0x77, 0x1c, 0x2a, 0x08}, // RGB
    {0x1c, 0x30, 0x60, 0x60, 0x61, 0x32, 0x1c}, // Standby
    {0x1f, 0x35, 0x55, 0x41, 0x5d, 0x5d, 0x7f}, // SD
    {0x08, 0x2a, 0x36, 0x63, 0x36, 0x2a, 0x08}, // Device
    {0x1c, 0x2a, 0x41, 0x49, 0x49, 0x22, 0x1c}, // About
    {0x7f, 0x41, 0x5d, 0x55, 0x5d, 0x41, 0x7f}, // Dashboard
    {0x1c, 0x08, 0x3e, 0x49, 0x4d, 0x41, 0x3e}, // Time Utilities
    {0x08, 0x1c, 0x0b, 0x6a, 0x3c, 0x08, 0x1c}, // USB
};
static_assert(sizeof(SettingsIcons) / sizeof(*SettingsIcons) == SettingCount, "Settings icons");

void settingsIcon(UiSurface& frame, int category, int x, int y, uint16_t color) {
    for (int row = 0; row < 7; ++row)
        for (int col = 0; col < 7; ++col)
            if (SettingsIcons[category][row] & (1 << (6 - col))) frame.drawPixel(x + col, y + row, color);
}

void clockString(char (&time)[16], uint32_t seconds, bool hours) {
    if (hours || seconds >= 3600)
        snprintf(time, sizeof(time), "%02lu:%02lu:%02lu", (unsigned long)(seconds / 3600),
            (unsigned long)(seconds / 60 % 60), (unsigned long)(seconds % 60));
    else
        snprintf(time, sizeof(time), "%02lu:%02lu", (unsigned long)(seconds / 60), (unsigned long)(seconds % 60));
}

void sizeString(char* out, size_t size, uint64_t bytes) {
    if (bytes >= 1000000000) snprintf(out, size, "%.2f GB", bytes / 1000000000.0);
    else if (bytes >= 1000000) snprintf(out, size, "%.2f MB", bytes / 1000000.0);
    else if (bytes >= 1000) snprintf(out, size, "%.1f KB", bytes / 1000.0);
    else snprintf(out, size, "%u B", unsigned(bytes));
}

void noteDate(const Note& note, const ClockDisplay& prefs, char* output, size_t size) {
    DateTime utc;
    if (sscanf(note.created, "%4d-%2d-%2dT%2d:%2d:%2dZ", &utc.year, &utc.month, &utc.day,
        &utc.hour, &utc.minute, &utc.second) != 6) {
        snprintf(output, size, "Time unknown");
        return;
    }
    int64_t epoch;
    if (!toUtc(utc, epoch)) {
        snprintf(output, size, "%.20s", note.created);
        return;
    }
    int hour = 0, minute = 0;
    char sign = 0;
    int offset = 0;
    if (sscanf(note.zone, "%c%2d:%2d", &sign, &hour, &minute) == 3
        && (sign == '+' || sign == '-') && hour >= 0 && hour <= 14 && minute >= 0 && minute <= 59)
        offset = (sign == '-' ? -1 : 1) * (hour * 60 + minute);
    DateTime local = utc;
    fromUtc(epoch, offset, local);
    char day[16], time[12];
    formatDate(local, prefs.date, day, sizeof(day));
    formatClock(local, prefs.time, time, sizeof(time));
    snprintf(output, size, "%s %s", day, time);
}

}

const char* settingLabel(int position) { return Settings[position]; }

bool Ui::begin() {
    canvas.setColorDepth(16);
    if (!canvas.createSprite(240, 135)) return false;
    canvas.setFont(&fonts::Font0);
    canvas.setTextWrap(false, false);
    canvas.setTextDatum(textdatum_t::top_left);
    return true;
}

void Ui::radioDisplay(bool active) {
#ifndef MNX_HOST
    if (active && target == &canvas) {
        target = &M5Cardputer.Display;
        canvas.deleteSprite();
        target->setFont(&fonts::Font0);
        target->setTextWrap(false, false);
        target->setTextDatum(textdatum_t::top_left);
    } else if (!active && target != &canvas && canvas.createSprite(240, 135)) {
        target = &canvas;
    }
#else
    (void)active;
#endif
    noteFrame.valid = hasStatus = false;
}

void Ui::blank() {
    auto& frame = *target;
    hasStatus = false;
    noteFrame.valid = false;
    frame.fillScreen(Void);
    present();
}

void Ui::clear() {
    auto& frame = *target;
    hasStatus = false;
    noteFrame.valid = false;
    frame.fillScreen(Void);
    for (int y = 2; y < 135; y += 4) frame.drawFastHLine(0, y, 240, Scan);
}

void Ui::present() { if (target == &canvas) canvas.pushSprite(0, 0); }

void Ui::region(int x, int y, int width, int height) {
    if (target != &canvas) return;
    auto& display = M5Cardputer.Display;
    display.setClipRect(x, y, width, height);
    canvas.pushSprite(0, 0);
    display.clearClipRect();
}

void Ui::text(const char* value, int x, int y, uint16_t color, uint8_t scale) {
    auto& frame = *target;
    frame.setTextSize(scale);
    frame.setTextColor(color);
    frame.drawString(value, x, y);
}

void Ui::centered(const char* value, int y, uint16_t color, uint8_t scale) {
    auto& frame = *target;
    frame.setTextSize(scale);
    text(value, (240 - frame.textWidth(value)) / 2, y, color, scale);
}

void Ui::right(const char* value, int x, int y, uint16_t color) {
    auto& frame = *target;
    frame.setTextSize(1);
    text(value, x - frame.textWidth(value), y, color);
}

void Ui::status(const Config& config, bool cardReady, bool quickReady) {
    menuCardReady = cardReady;
    tabReserved = config.capture.claims(TabKey);
    const auto& prefs = config.clockDisplay;
    const auto profile = config.power.profile;
    const char* power = profile == PowerProfile::PowerSave ? "SAVE" : profile == PowerProfile::Performance ? "PERF" : "BAL";
    snprintf(statusBar, sizeof(statusBar), "%s%s%s%s%s%s",
        prefs.storage ? (cardReady ? "SD OK " : "SD -- ") : "",
        prefs.quality ? (config.capture.global == Quality::Low ? "8K" : config.capture.global == Quality::High ? "24K" : "16K") : "", prefs.quality ? " " : "",
        prefs.power ? power : "", prefs.power ? " " : "", quickReady ? "QC" : "");
}

void Ui::drawWifi() {
    auto& frame = *target;
    frame.fillRect(111, 12, 20, 11, Void);
    if (wifiState == WifiState::AccessPoint) {
        text("AP", 116, 14, Pink);
        return;
    }
    if (wifiState == WifiState::ObtainingIp) { text("IP?", 112, 14, Amber); return; }
    const bool link = wifiState == WifiState::Connected;
    const bool error = wifiState == WifiState::Error;
    const auto color = wifiTrusted && link ? Green : link ? Cyan : error ? Red : Slate;
    for (int i = 0; i < 4; ++i)
        frame.fillRect(117 + i * 3, 21 - (i + 1) * 2, 2, (i + 1) * 2,
            link && i < wifiBars ? color : wifiState == WifiState::Scanning && i == wifiFrame ? Cyan : Line);
    if (wifiState == WifiState::Disabled) frame.drawLine(116, 13, 128, 21, Slate);
    else if (!link && wifiState != WifiState::Idle) frame.drawPixel(129, 13, error ? Red : Amber);
    else if (wifiTrusted) frame.drawPixel(129, 13, Green);
    if (link && (wifiServer == NetCheck::Pass || wifiServer == NetCheck::Fail))
        frame.drawRect(111, 16, 4, 4, wifiServer == NetCheck::Pass ? Green : Red);
}

void Ui::tickWifi(WifiState state, int signal, bool trusted, NetCheck server, bool partial) {
    const auto bars = signal >= -55 ? 4 : signal >= -67 ? 3 : signal >= -78 ? 2 : 1;
    const uint8_t phase = state == WifiState::Scanning ? millis() / 220 % 4 : 0;
    if (state == wifiState && bars == wifiBars && trusted == wifiTrusted && wifiFrame == phase && wifiServer == server) return;
    wifiState = state;
    wifiBars = bars;
    wifiTrusted = trusted;
    wifiFrame = phase;
    wifiServer = server;
    if (hasStatus && partial) {
        drawWifi();
        region(111, 12, 20, 11);
    }
}

void Ui::drawClock() {
    auto& frame = *target;
    frame.fillRect(112, 1, 128, 10, Void);
    right(clockBar, 232, 3, clockWarning ? Amber : Green);
}

void Ui::tickClock(const Config& config) {
    const auto now = millis();
    if (now - clockDrawAt < 200) return;
    clockDrawAt = now;
    char next[sizeof(clockBar)];
    config.statusClock(next, sizeof(next));
    const bool warning = !config.clockKnown() || config.clockEstimated();
    if (strcmp(next, clockBar) == 0 && warning == clockWarning) return;
    strcpy(clockBar, next);
    clockWarning = warning;
    if (hasStatus) {
        drawClock();
        region(112, 1, 128, 10);
    }
}

void Ui::tickBattery(const BatteryStatus& status, const BatterySettings& settings,
        bool show, bool visible, bool allowAnimation, uint32_t now) {
    auto& frame = *target;
    const auto next = batteryIndicator(status, settings, allowAnimation, now);
    if (show == showBattery && (!show || next == batteryView)) return;
    showBattery = show;
    batteryView = next;
    if (hasStatus && visible) {
        frame.fillRect(131, 12, 107, 11, Void);
        drawBattery();
        region(131, 12, 107, 11);
    }
}

void Ui::drawBattery() {
    auto& frame = *target;
    if (!showBattery) return;
    const auto glyph = batteryView.glyph;
    const bool charging = glyph == BatteryGlyph::Bolt || glyph == BatteryGlyph::EstimatedBolt;
    const auto color = batteryView.state == BatteryState::CriticalBattery ? Red
        : batteryView.state == BatteryState::LowBattery ? Amber
        : charging || glyph == BatteryGlyph::Plug ? Cyan
        : glyph == BatteryGlyph::Unknown && !batteryView.segments ? Slate : Green;
    char label[15] = {};
    if (batteryView.millivolts != HiddenBatteryValue) {
        if (batteryView.millivolts < 0) strcpy(label, "--mV");
        else snprintf(label, sizeof(label), "%dmV", batteryView.millivolts);
        text(label, 133, 14, Slate);
    }
    const int percent = batteryView.percentage;
    if (percent >= 0) snprintf(label, sizeof(label), "%s%d%%", glyph == BatteryGlyph::EstimatedBolt ? "~" : "", percent);
    else if (percent == -1) strcpy(label, "--%");
    else label[0] = 0;
    if (glyph == BatteryGlyph::Full) text("FULL", 170, 14, Green);
    if (glyph == BatteryGlyph::EstimatedBolt && percent == HiddenBatteryValue) strcpy(label, "~");
    right(label, 210, 14, color);
    frame.drawRect(213, 13, 18, 8, color);
    frame.fillRect(231, 15, 2, 4, color);
    for (int i = 0; i < BatterySegments; ++i)
        frame.fillRect(215 + 2 * i, 15, 1, 4, i < batteryView.segments ? color : Tile);
    if (charging) {
        frame.fillRect(219, 14, 7, 6, Void);
        frame.drawFastHLine(223, 13, 2, White);
        frame.drawFastHLine(222, 14, 2, White);
        frame.drawFastHLine(221, 15, 2, White);
        frame.drawFastHLine(220, 16, 5, White);
        frame.drawFastHLine(222, 17, 2, White);
        frame.drawFastHLine(221, 18, 2, White);
        frame.drawPixel(221, 19, White);
    } else if (glyph == BatteryGlyph::Unknown) {
        frame.fillRect(220, 14, 5, 6, Void);
        frame.drawFastHLine(220, 14, 4, White);
        frame.drawPixel(223, 15, White);
        frame.drawFastHLine(221, 16, 2, White);
        frame.drawPixel(221, 19, White);
    } else if (glyph == BatteryGlyph::Plug) {
        frame.fillRect(219, 14, 8, 6, Void);
        frame.drawFastHLine(220, 15, 2, White);
        frame.drawFastHLine(220, 18, 2, White);
        frame.fillRect(222, 15, 3, 4, White);
        frame.drawFastHLine(225, 17, 2, White);
    }
}

void Ui::top(const char* title) {
    auto& frame = *target;
    hasStatus = true;
    frame.fillRect(0, 0, 240, 24, Void);
    char heading[18];
    snprintf(heading, sizeof(heading), "%.17s", title);
    text(heading, 8, 3, Cyan);
    drawClock();
    text(statusBar, 8, 14, Slate);
    drawWifi();
    drawBattery();
    frame.drawFastHLine(7, 23, 226, Line);
}

void Ui::footer(const char* left, const char* extra) {
    auto& frame = *target;
    frame.fillRect(0, 119, 240, 16, Void);
    frame.drawFastHLine(7, 119, 226, Line);
    if (left) text(left, 8, 124, Cyan);
    if (extra) right(extra, 232, 124, Slate);
}

void Ui::progressBar(int x, int y, int width, int value, uint16_t color) {
    auto& frame = *target;
    frame.fillRect(x, y, width, 3, Line);
    frame.fillRect(x, y, constrain(value, 0, width), 3, color);
}

void Ui::icon(Icon shape, int x, int y, uint16_t color) {
    auto& frame = *target;
    switch (shape) {
        case Icon::Moon:
        case Icon::Sleep:
            frame.fillCircle(x + 9, y + 9, 7, color);
            frame.fillCircle(x + 13, y + 6, 6, Void);
            break;
        case Icon::Lightning:
        case Icon::Wake:
            frame.fillTriangle(x + 10, y + 1, x + 3, y + 10, x + 11, y + 10, color);
            frame.fillTriangle(x + 8, y + 18, x + 15, y + 8, x + 8, y + 8, color);
            break;
        case Icon::Hold:
            frame.drawRoundRect(x + 1, y + 7, 17, 10, 2, color);
            frame.fillTriangle(x + 5, y + 2, x + 14, y + 2, x + 9, y + 11, color);
            break;
        case Icon::Toggle:
            frame.drawRoundRect(x + 1, y + 5, 17, 10, 5, color);
            frame.fillCircle(x + 13, y + 10, 3, color);
            break;
        case Icon::Quality:
            for (int i = 0; i < 4; ++i) frame.fillRect(x + 2 + i * 4, y + 12 - i * 3, 3, 4 + i * 3, color);
            break;
        case Icon::Rgb:
            frame.fillCircle(x + 9, y + 5, 4, Red);
            frame.fillCircle(x + 5, y + 12, 4, Green);
            frame.fillCircle(x + 13, y + 12, 4, color);
            break;
        case Icon::Timer:
            frame.drawCircle(x + 9, y + 10, 7, color);
            frame.drawFastHLine(x + 6, y + 1, 7, color);
            frame.drawFastVLine(x + 9, y + 6, 5, color);
            frame.drawFastHLine(x + 9, y + 10, 4, color);
            break;
        case Icon::Standby:
            frame.drawArc(x + 9, y + 10, 7, 6, 310, 590, color);
            frame.drawFastVLine(x + 9, y + 1, 8, color);
            break;
        case Icon::Record:
            frame.fillRoundRect(x + 6, y + 1, 7, 11, 3, color);
            frame.drawLine(x + 3, y + 9, x + 3, y + 12, color);
            frame.drawLine(x + 3, y + 12, x + 6, y + 15, color);
            frame.drawLine(x + 6, y + 15, x + 12, y + 15, color);
            frame.drawLine(x + 12, y + 15, x + 15, y + 12, color);
            frame.drawLine(x + 15, y + 12, x + 15, y + 9, color);
            frame.drawFastVLine(x + 9, y + 15, 4, color);
            frame.drawFastHLine(x + 5, y + 18, 9, color);
            break;
        case Icon::Folder:
            frame.fillRect(x + 1, y + 4, 17, 13, color);
            frame.fillRect(x + 1, y + 2, 8, 3, color);
            frame.drawFastHLine(x + 2, y + 8, 15, Tile);
            break;
        case Icon::Sync:
            frame.fillRect(x + 2, y + 5, 14, 2, color);
            frame.fillTriangle(x + 12, y + 1, x + 18, y + 6, x + 12, y + 10, color);
            frame.fillRect(x + 3, y + 12, 14, 2, color);
            frame.fillTriangle(x + 7, y + 8, x + 1, y + 13, x + 7, y + 17, color);
            break;
        case Icon::Network:
            for (int r = 5; r <= 11; r += 3) frame.drawArc(x + 9, y + 15, r, r - 1, 220, 320, color);
            frame.fillCircle(x + 9, y + 15, 1, color);
            break;
        case Icon::Gear:
            frame.fillRect(x + 3, y + 3, 13, 13, color);
            frame.fillRect(x + 1, y + 7, 17, 5, color);
            frame.fillRect(x + 7, y + 1, 5, 17, color);
            frame.fillRect(x + 7, y + 7, 5, 5, Tile);
            break;
        case Icon::Info:
            frame.drawRect(x + 2, y + 1, 15, 17, color);
            frame.fillRect(x + 8, y + 5, 3, 2, color);
            frame.fillRect(x + 8, y + 9, 3, 5, color);
            break;
        case Icon::Play:
            frame.fillTriangle(x + 5, y + 2, x + 5, y + 16, x + 16, y + 9, color);
            break;
        case Icon::Pause:
            frame.fillRect(x + 5, y + 3, 3, 13, color);
            frame.fillRect(x + 11, y + 3, 3, 13, color);
            break;
        case Icon::Stop:
            frame.fillRect(x + 4, y + 4, 11, 11, color);
            break;
        case Icon::Sd:
            frame.fillTriangle(x + 4, y + 6, x + 9, y + 1, x + 15, y + 6, color);
            frame.fillRect(x + 4, y + 6, 12, 12, color);
            for (int i = 7; i < 15; i += 3) frame.drawFastVLine(x + i, y + 6, 4, Void);
            break;
        case Icon::Warning:
            frame.drawTriangle(x + 1, y + 17, x + 9, y + 1, x + 17, y + 17, color);
            frame.drawFastVLine(x + 9, y + 7, 5, color);
            frame.drawPixel(x + 9, y + 14, color);
            break;
        case Icon::Battery:
            frame.drawRoundRect(x, y + 6, 16, 8, 2, color);
            frame.fillRect(x + 17, y + 8, 2, 4, color);
            break;
        case Icon::Cassette:
            frame.drawRoundRect(x, y + 3, 19, 13, 2, color);
            frame.drawRect(x + 3, y + 6, 13, 5, color);
            frame.fillRect(x + 5, y + 7, 3, 3, color);
            frame.fillRect(x + 11, y + 7, 3, 3, color);
            frame.drawFastHLine(x + 6, y + 13, 7, color);
            break;
    }
}
namespace {

constexpr auto BootCorner = rgb(0x42c8c3), BootPulse = rgb(0xe64d96);
constexpr auto BootSquare = rgb(0x65fff0), BootShadow = rgb(0x103b45);
constexpr uint16_t BootInk[] = {
    rgb(0x65fff0), rgb(0x5cf8ea), rgb(0x53f1e5), rgb(0x4beae0), rgb(0x42e4da), rgb(0x39ddd4),
    rgb(0x36d1cb), rgb(0x32c5c3), rgb(0x2fb9ba), rgb(0x2bacb1), rgb(0x28a0a9), rgb(0x2494a0)
};
// Original ten-column glyph masks. Each bit covers a 2 x 2 pixel block.
constexpr uint16_t BootWordmark[][12] = {
    {0x387, 0x3cf, 0x37b, 0x37b, 0x333, 0x333, 0x303, 0x303, 0x303, 0x303, 0x303, 0x303}, // M
    {0x383, 0x3c3, 0x3c3, 0x363, 0x363, 0x333, 0x333, 0x31b, 0x31b, 0x30f, 0x30f, 0x307}, // N
    {0x3ff, 0x3ff, 0x380, 0x380, 0x380, 0x3fc, 0x3fc, 0x380, 0x380, 0x380, 0x3ff, 0x3ff}, // E
    {0x387, 0x3cf, 0x37b, 0x37b, 0x333, 0x333, 0x303, 0x303, 0x303, 0x303, 0x303, 0x303}, // M
    {0x0fc, 0x1fe, 0x387, 0x303, 0x303, 0x303, 0x303, 0x303, 0x303, 0x387, 0x1fe, 0x0fc}, // O
    {0x3fc, 0x3fe, 0x307, 0x303, 0x307, 0x3fe, 0x3fc, 0x31c, 0x30e, 0x307, 0x303, 0x303}, // R
    {0x1fe, 0x1fe, 0x078, 0x078, 0x078, 0x078, 0x078, 0x078, 0x078, 0x078, 0x1fe, 0x1fe}, // I
    {0x387, 0x387, 0x1ce, 0x1ce, 0x0fc, 0x078, 0x078, 0x0fc, 0x1ce, 0x1ce, 0x387, 0x387}, // X
};

struct PulsePoint { int x, y; };
constexpr PulsePoint BootSignal[] = {
    {70,27}, {77,27}, {77,20}, {82,20}, {82,34}, {88,34}, {88,12},
    {94,12}, {94,38}, {100,38}, {100,22}, {106,22}, {106,27}, {112,27}
};
constexpr int magnitude(int value) { return value < 0 ? -value : value; }
constexpr int signalLength(unsigned i) {
    return i ? signalLength(i - 1) + magnitude(BootSignal[i].x - BootSignal[i - 1].x)
                                   + magnitude(BootSignal[i].y - BootSignal[i - 1].y) : 0;
}

void bootCorners(UiSurface& frame, unsigned progress) {
    if (!progress) return;
    const int width = (20 * progress + 99) / 100;
    const int height = (16 * progress + 99) / 100;
    for (const int y : {7, 126}) {
        frame.fillRect(10, y, width, 2, BootCorner);
        frame.fillRect(230 - width, y, width, 2, BootCorner);
    }
    for (const int x : {10, 228}) {
        frame.fillRect(x, 7, 2, height, BootCorner);
        frame.fillRect(x, 128 - height, 2, height, BootCorner);
    }
}

void bootSignal(UiSurface& frame, unsigned progress) {
    constexpr unsigned points = sizeof(BootSignal) / sizeof(*BootSignal);
    int left = signalLength(points - 1) * progress / 32;
    for (unsigned i = 1; i < points && left > 0; ++i) {
        const auto start = BootSignal[i - 1];
        const auto end = BootSignal[i];
        const int distance = std::min(left, magnitude(end.x - start.x) + magnitude(end.y - start.y));
        const int x = start.x;
        const int y = end.y < start.y ? start.y - distance : start.y;
        const int width = end.y == start.y ? distance + 2 : 2;
        const int height = end.y == start.y ? 2 : distance + 2;
        frame.fillRect(x, y, width, height, BootPulse);
        frame.fillRect(240 - x - width, y, width, height, BootPulse);
        left -= distance;
    }
}

void bootGlyphRow(UiSurface& frame, uint16_t mask, int x, int y, uint16_t color) {
    for (int col = 0; col < 10;) {
        if (!(mask & (0x200 >> col))) { ++col; continue; }
        const int start = col++;
        while (col < 10 && (mask & (0x200 >> col))) ++col;
        frame.fillRect(x + 2 * start, y, 2 * (col - start), 2, color);
    }
}

void bootWordmark(UiSurface& frame, int rows) {
    for (const int depth : {2, 0}) {
        for (int row = 0; row < rows; ++row) {
            const int y = 49 + 2 * row + depth;
            const uint16_t ink = depth ? BootShadow : BootInk[row];
            if ((row >= 3 && row <= 5) || row >= 9) {
                frame.fillRect(16, y, 6, 2, ink);
                frame.fillRect(218, y, 6, 2, ink);
            }
            int x = 26;
            for (const auto& glyph : BootWordmark) {
                bootGlyphRow(frame, glyph[row], x, y, ink);
                x += 24;
            }
        }
    }
}

} // namespace


void Ui::boot(uint8_t stage, unsigned progress) {
    auto& frame = *target;
    clear();
    if (stage == 0) {
        bootCorners(frame, std::min(progress, 100u));
        centered("POWER ON", 91, Slate);
    } else {
        for (int x = -100; x <= 340; x += 44) frame.drawLine(120, 76, x, 134, rgb(0x331633));
        for (int y : {82, 91, 104, 122}) frame.drawFastHLine(0, y, 240, rgb(0x331633));
        bootCorners(frame, 100);
        bootSignal(frame, std::min(progress, 32u));
        if (progress >= 36) frame.fillRect(116, 24, 8, 8, BootSquare);
        if (progress >= 42) bootWordmark(frame, std::min(12u, (progress - 42) * 12 / 23));
        if (progress >= 65) centered("PERSONAL MEMORY TERMINAL", 82, rgb(0xd0a6df));
        progressBar(77, 97, 86, progress * 86 / 100, Cyan);
        if (progress >= 70) centered(Version, 108, White);
        if (progress >= 76) centered(Signature, 121, Slate);
    }
    present();
}

void Ui::recording(RecordState state, RecordIssue issue, const RecordingView& take,
    const CaptureInfo& capture, Quality quality, StopReason reason, CardSpace space,
    const DisplaySettings& display, SdIssue sdIssue, bool redraw) {
    auto& frame = *target;
    const bool quick = capture.mode != CaptureMode::Manual;
    const auto rate = sampleRate(quality);
    char time[16], size[20];
    clockString(time, take.bytes / (rate * 2), true);
    sizeString(size, sizeof(size), take.bytes ? take.bytes + WavHeaderSize : 0);

    if (redraw) {
        clear();
        top(quick ? "QUICK CAPTURE" : Product);
        const char* title = "PREPARING";
        uint16_t color = Amber;
        if (state == RecordState::Recording) { title = "RECORDING"; color = Red; }
        if (state == RecordState::Paused) title = "PAUSED";
        if (state == RecordState::Saving) { title = "FINALIZING"; color = Cyan; }
        if (state == RecordState::Saved) { title = "MEMORY SAVED"; color = Green; }
        if (state == RecordState::Error) {
            title = reason == StopReason::StorageFull ? "SD FULL" : issue == RecordIssue::Storage ? "SD SAVE ERROR"
                : issue == RecordIssue::Empty ? "NO AUDIO CAPTURED" : "MIC ERROR";
            color = Red;
        }
        frame.fillCircle(11, 34, 3, color);
        text(title, 19, 30, color);
        char format[28];
        const char* mode = capture.mode == CaptureMode::Hold ? "HOLD" : capture.mode == CaptureMode::Toggle ? "TOGGLE" : "MANUAL";
        snprintf(format, sizeof(format), "%s / %s %luK", mode, qualityName(quality), (unsigned long)(rate / 1000));
        right(format, 232, 30, Amber);
        const char* left = "ENTER Stop";
        const char* extra = nullptr;
        if (state == RecordState::Recording || state == RecordState::Paused || state == RecordState::Preparing) {
            const bool hardware = !strcmp(capture.trigger, "BTN_G0");
            if (capture.mode == CaptureMode::Hold) left = hardware ? "RELEASE BtnG0 TO SAVE" : "RELEASE KEY TO SAVE";
            else if (capture.mode == CaptureMode::Toggle) left = hardware ? "PRESS BtnG0 AGAIN TO SAVE" : "PRESS HOTKEY AGAIN TO SAVE";
            else {
                if (state == RecordState::Recording) left = "SPACE Pause";
                if (state == RecordState::Paused) left = "SPACE Resume";
                extra = "ENTER Stop";
            }
        }
        if (state == RecordState::Saving) left = "Finalizing WAV and SHA-256";
        if (state == RecordState::Saved || state == RecordState::Error) {
            left = quick ? "Returning shortly" : "ENTER Back";
            extra = "L Library";
        }
        footer(left, extra);
    }
    if (display.animation && state == RecordState::Recording) {
        frame.fillRect(7, 30, 10, 9, Void);
        frame.fillCircle(11, 34, millis() % 780 < 390 ? 4 : 2, Red);
        if (!redraw) region(7, 30, 10, 9);
    }
    frame.fillRect(8, 41, 224, 77, Void);
    centered(time, 43, White, 3);
    if (state == RecordState::Saved || state == RecordState::Error) {
        char diagnostic[40];
        if (state == RecordState::Error && issue == RecordIssue::Storage) {
            snprintf(diagnostic, sizeof(diagnostic), "SD-%03u %s", unsigned(sdIssue), sdMessage(sdIssue));
            centered(diagnostic, 75, Red);
        } else centered(take.label[0] ? take.label : "WAV / PCM", 75, White);
        centered(size, 88, Slate);
        const char* detail = state == RecordState::Error && issue == RecordIssue::Storage ? sdAction(sdIssue)
            : reason == StopReason::Limit ? "Duration limit reached"
            : reason == StopReason::StorageFull ? "SD space limit reached"
            : reason == StopReason::LowBattery ? "Stopped on low battery"
            : reason == StopReason::FormatLimit ? "WAV size limit reached"
            : take.dropped || reason == StopReason::AudioError ? "Check audio for gaps" : "";
        centered(detail, 104, state == RecordState::Error ? Red : Amber);
        if (redraw) present();
        else region(8, 41, 224, 77);
        return;
    }
    if (display.waveform) {
        frame.drawFastHLine(9, 80, 222, Line);
        for (int i = 0; i < 44; ++i) {
            const int height = std::max(1, take.waveform[i] / 22);
            frame.fillRect(10 + 5 * i, 80 - height, 2, 2 * height, take.waveform[i] > 200 ? Amber : Cyan);
        }
    }
    for (int i = 0; i < 22; ++i) {
        const bool on = state == RecordState::Recording && take.level > (i * 256 / 22);
        frame.fillRect(9 + i * 10, 94, 8, 2, on ? (i < 16 ? Green : Amber) : Line);
    }
    char details[30], freeText[16], sd[22];
    const auto elapsed = take.started ? (millis() - take.startedMs) / 1000 : 0;
    if (capture.limit) {
        const auto remaining = elapsed < capture.limit ? capture.limit - elapsed : 0;
        char left[16], limit[16];
        clockString(left, remaining, false);
        clockString(limit, capture.limit, false);
        snprintf(details, sizeof(details), "%s / %s left", left, limit);
    } else snprintf(details, sizeof(details), "%s", quick ? "Unlimited" : take.label);
    sizeString(freeText, sizeof(freeText), space.free > take.bytes ? space.free - take.bytes : 0);
    snprintf(sd, sizeof(sd), "SD %s free", freeText);
    text(details, 8, 100, Slate);
    right(size, 231, 100, White);
    text(take.dropped ? "CHECK AUDIO" : "PCM WAV / MONO", 8, 110, take.dropped ? Amber : Slate);
    right(sd, 231, 110, Slate);
    if (redraw) present();
    else region(8, 41, 224, 77);
}

void Ui::assignment(CaptureMode mode, Hotkey current, Hotkey candidate, const char* message) {
    clear();
    top(Product);
    icon(mode == CaptureMode::Hold ? Icon::Hold : Icon::Toggle, 16, 32, Amber);
    text(mode == CaptureMode::Hold ? "HOLD-TO-RECORD" : "TOGGLE-TO-RECORD", 43, 35, Amber, 2);
    char oldKey[14], newKey[14], line[38];
    hotkeyName(current, oldKey, sizeof(oldKey));
    hotkeyName(candidate, newKey, sizeof(newKey));
    snprintf(line, sizeof(line), "CURRENT %s    SELECTED %s", oldKey, newKey);
    text(line, 12, 62, Slate);
    text("PRESS A KEY OR BtnG0", 12, 76, White);
    text("ENTER / DEL RESERVED", 12, 89, Slate);
    if (message) text(message, 12, 104, Amber);
    footer("ENTER Assign", "DEL Cancel");
    present();
}

void Ui::timeFace(bool countdown, const char* digits, const char* state, const char* first, const char* second,
        const char* action, unsigned percent, bool redraw) {
    auto& frame = *target;
    if (redraw) {
        clear();
        top(Product);
        footer(tabReserved ? "< > Action  ENTER Run" : "< > Action  TAB Settings", "DEL Back");
    }
    frame.fillRect(0, 24, 240, 95, Void);
    const auto color = countdown ? Amber : Cyan;
    text(countdown ? "COUNTDOWN TIMER" : "STOPWATCH", 8, 30, color);
    right(state, 232, 30, Green);
    if (countdown) {
        constexpr int cx = 50, cy = 74;
        for (int i = 0; i < 60; ++i) {
            const float a = i * 0.104719755f;
            const auto ink = unsigned(i * 100) < 60 * percent ? Amber : Line;
            frame.drawLine(cx + int(sinf(a) * 24), cy - int(cosf(a) * 24),
                cx + int(sinf(a) * 28), cy - int(cosf(a) * 28), ink);
        }
        char label[8];
        snprintf(label, sizeof(label), "%u%%", percent);
        text(label, cx - int(strlen(label)) * 3, cy - 3, Amber);
        text(digits, 88, 52, Amber, strlen(digits) <= 8 ? 3 : 2);
        text(first, 91, 83, Slate);
        text(second, 91, 95, Green);
    } else {
        centered(digits, 46, color, strlen(digits) <= 12 ? 3 : 2);
        frame.drawFastHLine(8, 76, 224, Line);
        text(first, 8, 82, Slate);
        text(second, 8, 94, Slate);
    }
    right(action, 231, 108, White);
    if (redraw) present();
    else region(0, 24, 240, 95);
}

void Ui::timeAlert(bool alarm, const char* digits, const char* label, bool canSnooze, unsigned percent, bool redraw) {
    auto& frame = *target;
    if (redraw) {
        clear();
        top(Product);
        footer(canSnooze ? "SPACE Snooze" : "DEL Dismiss", "ENTER Stop");
    }
    frame.fillRect(0, 24, 240, 95, Void);
    text(alarm ? "ALARM ACTIVE" : "COUNTDOWN COMPLETE", 8, 30, alarm ? Pink : Amber);
    if (alarm) {
        frame.fillRoundRect(24, 53, 22, 30, 8, Amber);
        frame.fillTriangle(24, 76, 46, 76, 52, 86, Amber);
        frame.fillTriangle(24, 76, 46, 86, 18, 86, Amber);
        frame.fillCircle(35, 91, 3, Amber);
    } else icon(Icon::Timer, 26, 61, Amber);
    text(digits, 70, 50, alarm ? Pink : Amber, 4);
    text(label, 71, 84, White);
    progressBar(8, 108, 224, 224 * percent / 100, alarm ? Pink : Amber);
    if (redraw) present();
    else region(0, 24, 240, 95);
}

void Ui::brightnessEditor(uint8_t value, const char* message) {
    clear();
    top(Product);
    text("BRIGHTNESS PREVIEW", 8, 29, Amber);
    char level[6];
    snprintf(level, sizeof(level), "%u%%", (unsigned(value) * 100 + 127) / 255);
    centered(level, 49, White, 3);
    progressBar(30, 79, 180, value * 180 / 255, Amber);
    centered(message ? message : "< > Adjust", 100, message ? Amber : Slate);
    footer("ENTER Save", "DEL Cancel");
    present();
}

void Ui::phoneProgress(const char* stage, int code, bool removing) {
    clear();
    top("TRUSTED DEVICE");
    const bool compare = code >= 0;
    centered(compare ? "COMPARE BOTH CODES" : removing ? "REMOVE PHONE BOND" : "BLE TIME SYNC",34,Amber);
    char digits[12];
    if (compare) snprintf(digits,sizeof(digits),"%06u",unsigned(code));
    centered(compare ? digits : stage,58,Cyan,compare ? 3 : 2);
    centered(compare ? "Confirm only if identical" : removing ? "Automatic sync disabled" : "Keep your phone nearby",96,Slate);
    footer(compare ? "ENTER Match" : removing ? "Please wait" : "MMX TIME", removing ? nullptr : compare ? "DEL Reject" : "DEL Cancel");
    present();
}

void Ui::dateEditor(const DateTime& date, const ClockDisplay& prefs, int selection, const char* accuracy) {
    auto& frame = *target;
    clear();
    top(Product);
    text("SET DATE & TIME", 8, 29, Cyan);
    right("TAB Trusted Device",231,29,Amber);
    if (selection < 7) {
        const char* const names[] = {"DAY", "MONTH", "YEAR", "HOUR", "MIN", "SEC"};
        char values[6][8] = {};
        snprintf(values[0], sizeof(values[0]), "%02d", date.day);
        snprintf(values[1], sizeof(values[1]), "%s", monthName(date.month));
        snprintf(values[2], sizeof(values[2]), "%04d", date.year);
        snprintf(values[3], sizeof(values[3]), "%02d", date.hour);
        snprintf(values[4], sizeof(values[4]), "%02d", date.minute);
        snprintf(values[5], sizeof(values[5]), "%02d", date.second);
        for (int i = 0; i < 6; ++i) {
            const int x = 7 + i % 3 * 76;
            const int y = i < 3 ? 41 : 70;
            text(names[i], x + 3, y, Slate);
            frame.fillRoundRect(x, y + 9, 72, 17, 3, i == selection ? Selected : Tile);
            if (i == selection) frame.drawRoundRect(x, y + 9, 72, 17, 3, Cyan);
            text(values[i], x + (72 - int(strlen(values[i])) * 12) / 2, y + 10, i == selection ? Cyan : White, 2);
        }
        char offset[8], line[31];
        formatOffset(date.offset, offset, sizeof(offset));
        snprintf(line, sizeof(line), "%s / UTC%s", weekdayName(weekday(date)), offset);
        if (selection == 6) frame.drawRoundRect(7, 102, 96, 14, 3, Cyan);
        text(line, 10, 106, selection == 6 ? Cyan : Slate);
        right(accuracy, 231, 106, Amber);
    } else {
        const char* const names[] = {"Date format", "Time format", "Clock style", "Show clock", "Show battery", "Show SD", "Show power", "Show quality"};
        const auto on = [](bool enabled) { return enabled ? "ON" : "OFF"; };
        const char* const values[] = {dateFormatName(prefs.date), timeFormatName(prefs.time), clockStyleName(prefs.style),
            on(prefs.clock), on(prefs.battery), on(prefs.storage), on(prefs.power), on(prefs.quality)};
        const int chosen = selection - 7;
        const int first = std::max(0, std::min(chosen - 2, 3));
        frame.fillRect(233, 41, 2, 64, Line);
        frame.fillRect(233, 41 + 24 * chosen / 7, 2, 40, Cyan);
        for (int i = first; i < first + 5; ++i) {
            const int y = 41 + (i - first) * 13;
            frame.fillRect(7, y, 223, 12, i == chosen ? Selected : Tile);
            text(names[i], 11, y + 2, White);
            right(values[i], 225, y + 2, i == chosen ? Cyan : Slate);
        }
        char preview[25];
        formatDate(date, prefs.date, preview, sizeof(preview));
        text(preview, 9, 109, Slate);
    }
    footer("< > Field  ^ v Adjust", "ENTER Save  DEL");
    present();
}

void Ui::controls(ControlPage page, const ControlRow* rows, int count, int selection, const char* tip, const char* heading) {
    auto& frame = *target;
    constexpr const char* titles[] = {"POWER MANAGEMENT", "QUICK CAPTURE", "RECORDING QUALITY",
        "RECORDING DURATION", "LED & INDICATORS", "RECORDING FEEDBACK", "SOUND PROFILES",
        "LED EVENT", "DISPLAY & INTERFACE", "QUICK CAPTURE DISPLAY", "FEEDBACK PREVIEW",
        "DEVICE SETTINGS", "STORAGE DIAGNOSTICS", "BATTERY MONITOR", "BATTERY DIAGNOSTICS", "TIME CONTROL", "NETWORK", "HOME SCREEN & CLOCK", "RGB STUDIO",
        "HOLD-TO-RECORD", "TOGGLE-TO-RECORD", "HARDWARE BUTTON", "BUTTON DIAGNOSTICS",
        "MAIN MENU LAYOUT", "CAROUSEL SETTINGS"};
    constexpr uint8_t icons[] = {6, 2, 3, 1, 5, 4, 4, 5, 0, 0, 4, 8, 7, 6, 9, 1, 0, 10, 5, 2, 2, 8, 8, 0, 0};
    static_assert(sizeof(icons) == sizeof(titles) / sizeof(*titles), "Control page icons");
    static_assert(sizeof(icons) == int(ControlPage::Carousel) + 1, "Control page labels");
    const int pageIndex = int(page);
    if (!rows || count <= 0 || pageIndex < 0 || pageIndex >= int(sizeof(titles) / sizeof(*titles))) return;
    selection = std::max(0, std::min(selection, count - 1));
    const auto color = page == ControlPage::Led || page == ControlPage::LedEvent || page == ControlPage::RgbStudio ? Pink
        : page == ControlPage::Quick || page == ControlPage::Backlight ? Amber
        : page == ControlPage::QuickDisplay ? Green : Cyan;
    clear();
    top(Product);
    text(heading ? heading : titles[pageIndex], 8, 28, color);
    settingsIcon(frame, icons[pageIndex], 224, 28, color);
    if (count > 5) {
        frame.fillRect(233, 40, 2, 73, Line);
        const int height = 73 * 5 / count;
        frame.fillRect(233, 40 + (73 - height) * selection / (count - 1), 2, height, color);
    }
    const int first = std::max(0, std::min(selection - 2, count - 5));
    for (int i = first; i < std::min(count, first + 5); ++i) {
        const int y = 40 + (i - first) * 15;
        frame.fillRoundRect(7, y, 223, 14, 3, i == selection ? Selected : Tile);
        if (i == selection) frame.drawRoundRect(7, y, 223, 14, 3, color);
        text(rows[i].label, 12, y + 4, White);
        const auto& row = rows[i];
        if (row.meter >= 0) {
            frame.fillRect(135, y + 7, 45, 3, Line);
            frame.fillRect(135, y + 7, row.meter * 45 / 255, 3, color);
        } else if (row.swatch <= 0xffffff) {
            frame.fillRect(166, y + 4, 8, 8, rgb(row.swatch));
            frame.drawRect(165, y + 3, 10, 10, Slate);
        } else if (!strcmp(row.value, "ON") || !strcmp(row.value, "OFF")) {
            const bool enabled = row.value[1] == 'N';
            const auto ink = enabled ? color : Slate;
            frame.drawRoundRect(181, y + 4, 17, 7, 3, ink);
            frame.fillCircle(enabled ? 194 : 185, y + 7, 2, ink);
        }
        right(rows[i].value, 225, y + 4, i == selection ? color : Slate);
    }
    if (page == ControlPage::Duration)
        text("Take ends and saves at its limit", 18, 81, Slate);
    if (page == ControlPage::MenuLayout) footer(tip, strlen(tip) <= 25 ? "DEL Cancel" : nullptr);
    else footer(tip, strlen(tip) <= 27 ? "DEL Back" : nullptr);
    present();
}

void Ui::library(const LibraryPage& page, int selection, const char* message, const ClockDisplay& prefs, const MusicBrowser& music) {
    auto& frame = *target;
    clear();
    char count[29];
    snprintf(count, sizeof(count), "ENTER Open / %u note%s", unsigned(page.total), page.total == 1 ? "" : "s");
    top(Product);
    text("<   VOICE NOTES", 8, 28, music.active ? Slate : Cyan);
    right("PLAYLIST    >", 232, 28, music.active ? Cyan : Slate);
    if (music.active) {
        const int start = music.index / 4 * 4;
        if (music.scanning() || !music.count) centered(music.scanning() ? "Reading..." :
            music.error ? music.error : "No WAV or MP3 files", 71, Slate);
        else for (int i = start; i < music.count && i < start + 4; ++i) {
            const int y = 40 + (i - start) * 19;
            const bool focus = i == music.index;
            frame.fillRoundRect(7, y, 226, 17, 3, focus ? Selected : Tile);
            const auto ink = focus ? Cyan : White;
            text(music.folder(i) ? "/" : ">", 12, y + 5, focus ? ink : Slate);
            char name[34];
            const char* raw = music.name(i);
            if (strlen(raw) > 33) snprintf(name, sizeof(name), "%.21s...%.9s", raw, raw + strlen(raw) - 9);
            else strcpy(name, raw);
            for (char* ch=name; *ch; ++ch) if ((unsigned char)*ch >= 127) *ch = '?';
            text(name, 25, y + 5, ink);
        }
        snprintf(count, sizeof(count), "ENTER Open   %d/%d", music.count ? music.index+1 : 0, music.count);
        footer(music.error ? music.error : count, "DEL Back");
        present();
        return;
    }
    if (!page.count) centered("No audio notes", 62, Slate);
    for (size_t i = 0; i < page.count; ++i) {
        const auto& note = page.entries[i];
        const int y = 39 + 20 * i;
        frame.fillRoundRect(7, y, 226, 19, 3, int(i) == selection ? Selected : Tile);
        if (int(i) == selection) frame.drawRoundRect(7, y, 226, 19, 3, Cyan);
        text(int(i) == selection ? ">" : ".", 12, y + 3, Cyan);
        char name[27], line[38], time[16];
        snprintf(name, sizeof(name), "%.26s", note.title);
        clockString(time, note.bytes / (note.rate * 2), false);
        text(name, 23, y + 2, White);
        char date[26];
        noteDate(note, prefs, date, sizeof(date));
        snprintf(line, sizeof(line), "%s", date);
        text(line, 23, y + 10, Slate);
        right(time, 226, y + 7, Cyan);
    }
    footer(message ? message : count, "DEL Back");
    present();
}

void Ui::note(const Note& note, bool extra, int action, const ClockDisplay& prefs) {
    clear();
    top(extra ? "CHECKSUM" : "NOTE DETAILS");
    char time[16], size[17], line[39];
    clockString(time, note.bytes / (note.rate * 2), true);
    sizeString(size, sizeof(size), note.size);
    text(note.title, 8, 30, White);
    if (extra) {
        text("SHA-256", 8, 49, Cyan);
        snprintf(line, sizeof(line), "%.32s", note.sha[0] ? note.sha : "Pending recovery");
        text(line, 8, 64, Slate);
        text(strlen(note.sha) == 64 ? note.sha + 32 : "", 8, 77, Slate);
        footer("ENTER Details", "DEL Back");
    } else {
        snprintf(line, sizeof(line), "Category %.27s", note.category[0] ? note.category : "Unfiled");
        text(line, 8, 45, Slate);
        char date[25];
        noteDate(note, prefs, date, sizeof(date));
        snprintf(line, sizeof(line), "%s  %s", date, note.zone);
        text(line, 8, 58, Slate);
        snprintf(line, sizeof(line), "%s  %s  %s", time, size, note.quality);
        text(line, 8, 71, Slate);
        text(note.id, 8, 84, Slate);
        constexpr const char* names[] = {"Play", "Rename", "Category", "SHA-256", "Delete"};
        snprintf(line, sizeof(line), "<  %s  >", names[action]);
        centered(line, 102, action == 4 ? Red : Amber);
        footer("ENTER Select", "DEL Back");
    }
    present();
}

void Ui::player(const Note& note, const Player& player, uint8_t volume, uint8_t step, bool redraw) {
    auto& frame = *target;
    if (redraw) {
        clear();
        const auto& t = player.track;
        const bool music = t.format != MmxFormat::None;

        top(music ? "MMX PLAYLIST" : "MEMORY PLAYER");
        char title[33];
        snprintf(title, sizeof(title), "%.32s", music ? t.title : note.title);
        centered(title, 75, White);
        char format[40];
        if (music) {
            snprintf(format, sizeof(format), "%.17s%s%.17s", t.artist, t.album[0] ? " / " : "", t.album);
        } else snprintf(format, sizeof(format), "%lu kHz / PCM / MONO", (unsigned long)(player.rate() / 1000));
        centered(format, 85, Slate);
        footer("</> 10s / hold   [] Track", "DEL Back");
    }
    if (player.track.format != MmxFormat::None) {
        char stats[28];
        snprintf(stats, sizeof(stats), "%s %uHz %uk Q%u", player.track.format == MmxFormat::Mp3 ?
            "MP3" : "PCM", unsigned(player.rate()), player.kbps, player.buffers());
        frame.fillRect(48, 25, 144, 8, Void);
        centered(stats, 25, Slate);
    }
    frame.fillRect(48, 33, 144, 40, Void);
    frame.fillRoundRect(70, 33, 100, 36, 4, Tile);
    frame.drawRoundRect(70, 33, 100, 36, 4, Cyan);
    frame.drawRect(79, 37, 82, 21, Line);
    const int arms[][2] = {{0,-6}, {4,-4}, {6,0}, {4,4}, {0,6}, {-4,4}, {-6,0}, {-4,-4}};
    for (int x : {92, 148}) {
        frame.drawCircle(x, 47, 7, Cyan);
        for (int i = 0; i < 4; ++i) {
            const auto& arm = arms[(step + 2 * i) % 8];
            frame.drawLine(x, 47, x + arm[0], 47 + arm[1], Cyan);
        }
    }
    text("MNX", 111, 44, Green);
    frame.drawLine(111, 61, 102, 68, Line);
    frame.drawLine(111, 61, 130, 61, Line);
    frame.drawLine(130, 61, 138, 68, Line);
    const bool playing = player.state() == PlayState::Playing;
    icon(playing ? Icon::Pause : Icon::Play, 174, 42, Cyan);

    frame.fillRect(8, 96, 224, 21, Void);
    const auto total = player.length(), current = player.position();
    progressBar(8, 97, 224, total ? uint64_t(std::min(current,total)) * 224 / total : 0, Cyan);
    char from[16], to[16], sound[24];
    const auto bytesPerSecond = std::max<uint32_t>(1, player.rate() * 2);
    clockString(from, current / bytesPerSecond, false);
    clockString(to, total / bytesPerSecond, false);
    text(from, 8, 105, Cyan);
    snprintf(sound, sizeof(sound), "%s %s / %u%%", usbAudio::selected() ? "USB" : "SPACE", playing ? "PAUSE" : "PLAY", usbAudio::selected() ? usbAudio::volume() : unsigned(volume) * 100 / 255);
    centered(sound, 105, Slate);
    right(to, 232, 105, White);
    if (redraw) present();
    else {
        region(48, 25, 144, 48);
        region(8, 96, 224, 21);
    }
}

void Ui::connect(const MmxConnect& usb, bool full, bool ready, const char* message) {
    auto& frame = *target;
    using U = MmxConnect;
    clear();
    text("MMX CONNECT", 9, 6, Amber);
    right(usb.active ? "USB STORAGE ACTIVE" : Product, 231, 6, Cyan);
    frame.drawFastHLine(7, 19, 226, Line);
    const auto* scope = full ? "Full SD Card" : "MNEMORIX Directory";
    const auto* mode = full ? "MSC" : "CDC";
    const auto* state = usb.state(millis());
    const auto* owner = usb.active ? "USB" : ready ? "LOCAL" : "NO SD";
    const auto pair = [&](int y, const char* a, const char* b) {
        text(a, 10, y, Slate);
        right(b, 230, y, Cyan);
    };
    if (usb.page == U::Warning || usb.page == U::Stop || usb.page == U::CaptureBlocked) {
        const bool start = usb.page == U::Warning, stop = usb.page == U::Stop;
        centered(start ? "FULL SD ACCESS" : stop ? "SAFE EJECT" : "USB STORAGE ACTIVE", 34, Amber);
        centered(start ? "The computer will have access" : stop ? "Finish copying. Eject on computer." : "Eject USB storage", 57, White);
        centered(start ? "to all files on the SD card." : stop ? "Confirm only after safe removal." : "to start recording.", 71, White);
        if (start) centered("Continue?", 93, Amber);
        footer(start ? "ENTER Continue" : stop ? "ENTER Ejected" : "ENTER OK", "DEL Back");
    } else if (usb.page == U::Settings) {
        const char* names[] = {"Access Scope","Connection Behavior","Diagnostics","Connection Information"};
        for (int i=0; i<4; ++i) {
            int y = 31+i*21;
            if (usb.row == i) frame.fillRoundRect(6,y-5,228,17,3,Selected);
            pair(y,names[i],i ? ">" : scope);
        }
        footer(message ? message : "ENTER Select", "DEL Back");
    } else if (usb.page == U::Info) {
        pair(31, "USB transport",mode);
        pair(48, "Root",full ? "/" : "/MNEMORIX/");
        pair(65, "Access", "READ + WRITE");
        pair(82, "Client",full ? "System disk manager" : "mmx_connect.py");
        pair(99, "Music", "MNEMORIX/MMX/MUSIC");
        footer("USB data cable", "DEL Back");
    } else if (usb.page == U::Behavior) {
        pair(31, "Activation", "MANUAL");
        pair(48, "Auto exposure", "OFF");
        pair(65, "Eject warning", "ON");
        pair(82, "Full SD", "USB MSC");
        pair(99, "Directory", "CDC / mmx_connect.py");
        footer("USB data cable", "DEL Back");
    } else if (usb.page == U::Diagnostics) {
        char value[32];
        pair(26,"USB",mode);
        pair(39,"Host",usb.suspended ? "SUSPENDED" : usb.host ? "DETECTED" : "NONE");
        pair(52,"Scope",scope);
        pair(65,"SD owner",owner);
        pair(78,"Session",state);
        snprintf(value,sizeof(value),"%llu / %u",(unsigned long long)usb.bytes, unsigned(ESP.getFreeHeap()));
        pair(91,"Bytes / heap",value);
        pair(104,"Error",usb.error ? usb.error : "-");
        footer("Diagnostics", "DEL Back");
    } else {
        pair(26,"USB STATUS",state);
        text("ACCESS SCOPE",10,41,Slate);
        for (int i=0; i<2; ++i) {
            int y=55+i*15;
            const bool yes = bool(i) != full;
            frame.drawCircle(15,y+3,4,yes ? Cyan : Slate);
            if (yes) frame.fillCircle(15,y+3,2,Cyan);
            text(i ? "MNEMORIX Directory" : "Full SD Card",26,y,yes ? White : Slate);
        }
        frame.fillRoundRect(7,84,226,16,3,Tile);
        pair(88,full ? "/" : "/MNEMORIX/",full ? "MSC / R+W" : "CDC / R+W");
        if (message) centered(message,106,Amber);
        else {
            text(usb.active ? "[ STOP ]" : "[ START ]",39,106,usb.focusSet ? Slate : Cyan);
            right(usb.active ? "[ DIAG ]" : "[ SET ]",202,106,usb.focusSet ? Cyan : Slate);
        }
        footer(usb.active ? "ENTER Select" : "UP/DN Scope  <> Select", "DEL Back");
    }
    present();
}

void Ui::settings(int active, const char* message) {
    auto& frame = *target;
    clear();
    top(Product);
    text("SETTINGS", 8, 28, Amber);
    const int first = std::max(0, std::min(active - 2, SettingCount - 5));
    constexpr uint16_t colors[] = {Amber, Cyan, Amber, Cyan, Green, Pink, Cyan, Green, Slate, Violet, Cyan, Pink, Amber};
    static_assert(sizeof(colors) / sizeof(*colors) == SettingCount, "Settings colors");
    frame.fillRect(233, 40, 2, 73, Line);
    frame.fillRect(233, 40 + 36 * active / (SettingCount - 1), 2, 37, Amber);
    for (int i = first; i < first + 5; ++i) {
        const int y = 40 + (i - first) * 15;
        frame.fillRoundRect(7, y, 223, 14, 3, i == active ? Selected : Tile);
        if (i == active) frame.drawRoundRect(7, y, 223, 14, 3, Amber);
        settingsIcon(frame, i, 13, y + 3, colors[i]);
        text(settingLabel(i), 25, y + 3, i == active ? Amber : White);
        right(">", 225, y + 3, Slate);
    }
    footer(message ? message : "ENTER Open", "DEL Back");
    present();
}

void Ui::about(unsigned page, const char* device, CardSpace space) {
    auto& frame = *target;
    clear();
    if (page == 2) {
        top("REPOSITORY");
        frame.qrcode(Repository, 75, 26, 90, 4, true);
        footer("ENTER About", "DEL Back");
    } else {
        top(page == 0 ? Product : "DEVICE STATUS");
        if (page == 0) {
            text("PERSONAL MEMORY TERMINAL", 8, 30, Pink);
            text(Signature, 8, 42, White);
            char line[39];
            snprintf(line, sizeof(line), "%s  %s", Version, Build);
            text(line, 8, 55, Slate);
            text(__DATE__, 8, 67, Slate);
            text("PolyForm Noncommercial", 8, 80, Slate);
            if (strlen(Repository) <= 38) text(Repository, 8, 93, Cyan);
            else {
                snprintf(line, sizeof(line), "%.38s", Repository);
                text(line, 8, 93, Cyan);
                snprintf(line, sizeof(line), "%.38s", Repository + 38);
                text(line, 8, 104, Cyan);
            }
        } else {
            char line[39], freeText[14], total[14];
            snprintf(line, sizeof(line), "%s / ESP32-S3 rev %u", boardName(), ESP.getChipRevision());
            text(line, 8, 30, White);
            const auto* part = esp_ota_get_running_partition();
            snprintf(line, sizeof(line), "Flash %lu MB / App slot %lu KB", (unsigned long)(ESP.getFlashChipSize() >> 20),
                part ? (unsigned long)(part->size >> 10) : 0);
            text(line, 8, 43, Slate);
            snprintf(line, sizeof(line), "Heap %lu/%lu KB free", (unsigned long)(ESP.getFreeHeap() >> 10),
                (unsigned long)(ESP.getHeapSize() >> 10));
            text(line, 8, 56, Slate);
            sizeString(freeText, sizeof(freeText), space.free);
            sizeString(total, sizeof(total), space.capacity);
            snprintf(line, sizeof(line), "SD %s free / %s", freeText, total);
            text(line, 8, 69, Slate);
            snprintf(line, sizeof(line), "Device %.12s", device);
            text(line, 8, 82, Slate);
            snprintf(line, sizeof(line), "Uptime %lu seconds", (unsigned long)(millis() / 1000));
            text(line, 8, 95, Slate);
        }
        footer("ENTER Next   Q Repository QR", "DEL Back");
    }
    present();
}

void Ui::notice(const char* title, const char* first, const char* second, bool warning) {
    clear();
    top(warning ? Product : title);
    icon(warning ? Icon::Warning : Icon::Info, 110, 32, warning ? Amber : Cyan);
    if (warning) centered(title, 55, Amber);
    centered(first, warning ? 72 : 65, White);
    centered(second, warning ? 86 : 80, Slate);
    footer("ENTER / DEL Back");
    present();
}

void Ui::editor(const char* title, const char* value, const char* detail, const char* error, bool cancel) {
    auto& frame = *target;
    clear();
    top(title);
    text(detail, 8, 39, Slate);
    frame.fillRoundRect(7, 58, 226, 19, 3, Selected);
    text(value, 11, 63, White);
    if (error) text(error, 8, 80, Amber);
    frame.fillRoundRect(38, 94, 72, 17, 3, cancel ? Tile : Selected);
    frame.fillRoundRect(130, 94, 72, 17, 3, cancel ? Selected : Tile);
    text("SAVE", 62, 99, cancel ? Slate : Cyan);
    text("CANCEL", 148, 99, cancel ? Cyan : Slate);
    footer("TAB Choose  ENTER", "HOLD DEL Cancel");
    present();
}

void Ui::confirm(const char* title, const char* detail, const char* action, bool selected) {
    auto& frame = *target;
    clear();
    top(title);
    icon(Icon::Warning, 110, 36, Amber);
    centered(detail, 71, White);
    frame.fillRoundRect(36, 92, 75, 17, 3, selected ? Tile : Selected);
    frame.fillRoundRect(129, 92, 75, 17, 3, selected ? RedTile : Tile);
    text("CANCEL", 55, 97, selected ? Slate : Cyan);
    text(action, 147, 97, selected ? Red : Slate);
    footer("< > Choose  ENTER", "DEL Cancel");
    present();
}

}
