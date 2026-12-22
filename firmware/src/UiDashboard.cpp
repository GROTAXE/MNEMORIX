#include "Ui.h"

#include <algorithm>
#include <cstring>

namespace mnx {
namespace {
constexpr uint16_t rgb565(uint32_t color) {
    return ((color >> 8) & 0xf800) | ((color >> 5) & 0x07e0) | ((color >> 3) & 0x001f);
}
constexpr uint16_t Void = rgb565(0x080b14), Scan = rgb565(0x101523), Tile = rgb565(0x111a29);
constexpr uint16_t Line = rgb565(0x283a4e), Slate = rgb565(0x8195a9), White = rgb565(0xe5eff5);
constexpr uint16_t Cyan = rgb565(0x00e5cc), Pink = rgb565(0xff318c), Amber = rgb565(0xffbf40);
constexpr uint16_t Green = rgb565(0x67f58b), Red = rgb565(0xff394f);

void background(UiSurface& frame, WatchBackground style, int x, int y, int w, int h) {
    frame.fillRect(x, y, w, h, Void);
    if (style == WatchBackground::Scanlines || style == WatchBackground::Grid) {
        const int pitch = style == WatchBackground::Grid ? 12 : 5;
        for (int line = y + (pitch - y % pitch) % pitch; line < y + h; line += pitch)
            frame.drawFastHLine(x, line, w, Scan);
    }
    if (style == WatchBackground::Grid)
        for (int line = x + (12 - x % 12) % 12; line < x + w; line += 12)
            frame.drawFastVLine(line, y, h, Scan);
}

uint16_t cellColor(const BatteryIndicator& battery) {
    if (battery.state == BatteryState::CriticalBattery) return Red;
    if (battery.state == BatteryState::LowBattery) return Amber;
    if (battery.glyph == BatteryGlyph::Bolt || battery.glyph == BatteryGlyph::EstimatedBolt || battery.glyph == BatteryGlyph::Plug) return Cyan;
    return battery.percentage < 0 ? Slate : Green;
}

const char* shortLink(WifiState state, bool trusted) {
    if (state == WifiState::Connected) return trusted ? "TRUST" : "LINK";
    if (state == WifiState::Disabled) return "OFF";
    if (state == WifiState::Error) return "ERROR";
    if (state == WifiState::Idle) return "IDLE";
    if (state == WifiState::AccessPoint) return "AP";
    if (state == WifiState::ObtainingIp) return "DHCP";
    return "BUSY";
}

void freeLabel(char* out, size_t size, uint64_t bytes) {
    if (bytes >= 1000000000) snprintf(out, size, "%llu.%02lluG", (unsigned long long)(bytes / 1000000000),
        (unsigned long long)(bytes / 10000000 % 100));
    else if (bytes >= 1000000) snprintf(out, size, "%lluM", (unsigned long long)(bytes / 1000000));
    else snprintf(out, size, "%lluK", (unsigned long long)(bytes / 1000));
}

struct DialMarks {
    DialPoint outer[60], inner[60];
    DialMarks() {
        for (unsigned i = 0; i < 60; ++i) {
            outer[i] = dialPoint(i / 60.0, 40);
            inner[i] = dialPoint(i / 60.0, i % 5 == 0 ? 34 : 37);
        }
    }
};
}

void Ui::dashboard(const DashboardView& view, const DashboardSettings& prefs, uint8_t changed, bool redraw, bool preview) {
    auto& frame = *target;
    constexpr int Width = 240;
    const auto face = prefs.face;
    const auto style = dashboardBackground(prefs);
    const auto accent = rgb565(dashboardAccent(prefs));
    const bool minimal = face == WatchFace::Minimal;
    const bool analog = face == WatchFace::AnalogClassic;
    const bool terminal = face == WatchFace::CrtTerminal;
    const bool cyber = face == WatchFace::CyberDashboard;
    const bool known = view.clock.accuracy != ClockAccuracy::Unknown;
    const bool estimate = view.clock.accuracy == ClockAccuracy::Estimated;
    if (redraw) {
        clear();
        hasStatus = false;
        background(frame, style, 0, 23, Width, 96);
        if (!minimal) text(terminal ? "MNX / CLOCK" : Product, 8, 3, accent, terminal ? 1 : 2);
        if (face == WatchFace::DigitalNeon) {
            for (const int x : {8, 231}) {
                frame.drawFastVLine(x, 25, 8, accent);
                frame.drawFastVLine(x, 98, 8, accent);
            }
            for (const int y : {25, 105}) {
                frame.drawFastHLine(8, y, 15, accent);
                frame.drawFastHLine(217, y, 15, accent);
            }
        }
    }
    if (changed & EntranceChanged) {
        frame.fillRect(0, 19, Width, 4, Void);
        if (!minimal || view.entrance < 24) {
            frame.drawFastHLine(8, 21, 224, Line);
            if (view.entrance) frame.drawFastHLine(8, 21, view.entrance * 224 / 24, view.entrance < 24 ? accent : Line);
        }
        if (!redraw) region(0, 19, Width, 4);
    }
    if (changed & ClockChanged) {
        const auto& clock = view.clock;
        const int digitCount = strlen(clock.digits);
        char date[32];
        snprintf(date, sizeof(date), "%s%s%s", clock.weekday, clock.weekday[0] && clock.date[0] ? " / " : "", clock.date);
        if (analog) {
            constexpr int cx = 59, cy = 64;
            static const DialMarks marks;
            background(frame, style, 4, 23, 232, 85);
            frame.fillCircle(cx, cy, 41, Tile);
            frame.drawCircle(cx, cy, 41, Line);
            for (unsigned i = 0; i < 60; ++i) {
                const auto& in = marks.inner[i];
                const auto& out = marks.outer[i];
                frame.drawLine(cx + in.x, cy + in.y, cx + out.x, cy + out.y, i % 5 ? Slate : accent);
            }
            text("12", cx - 6, cy - 31, White); text("3", cx + 27, cy - 3, White);
            text("6", cx - 3, cy + 24, White); text("9", cx - 32, cy - 3, White);
            if (known) {
                const auto& h = clock.hands;
                frame.drawLine(cx, cy, cx + h.hour.x, cy + h.hour.y, Slate);
                frame.drawLine(cx + 1, cy, cx + h.hour.x + 1, cy + h.hour.y, Slate);
                frame.drawLine(cx, cy, cx + h.minute.x, cy + h.minute.y, accent);
                frame.drawLine(cx + 1, cy, cx + h.minute.x + 1, cy + h.minute.y, accent);
                if (prefs.seconds) frame.drawLine(cx, cy, cx + h.second.x, cy + h.second.y, Pink);
                frame.fillCircle(cx, cy, 3, White);
            }
            if (prefs.analogReadout || !known) {
                text(clock.digits, 119, 41, accent, digitCount > 5 ? 2 : 3);
                if (clock.meridiem[0]) text(clock.meridiem, 218, 48, Slate);
            }
            if (clock.weekday[0]) text(clock.weekday, 120, 71, Pink, 2);
            if (clock.date[0]) text(clock.date, 120, 90, Slate);
            if (estimate) text("~ EST", 197, 71, Amber);
            if (!redraw) region(4, 23, 232, 85);
        } else if (cyber) {
            background(frame, style, 0, 23, Width, 49);
            text(clock.digits, 9, 30, accent, digitCount > 5 ? 3 : 4);
            if (clock.meridiem[0]) right(clock.meridiem, 230, 41, Slate);
            text(date, 9, 63, Slate);
            if (estimate) right("~ EST", 231, 63, Amber);
            if (!redraw) region(0, 23, Width, 49);
        } else {
            background(frame, style, 24, 27, 192, 77);
            if (terminal && digitCount <= 5) text(">", 19, 54, accent);
            centered(clock.digits, minimal ? 42 : 36, accent, digitCount > 5 ? 4 : 6);
            if (clock.meridiem[0] || estimate) {
                char quality[18];
                snprintf(quality, sizeof(quality), "%s%s%s", clock.meridiem,
                    clock.meridiem[0] && estimate ? "  " : "", estimate ? "~ EST" : "");
                right(quality, 215, 83, estimate ? Amber : Slate);
            }
            centered(date, minimal ? 95 : 92, terminal ? accent : minimal ? Slate : Pink, strlen(date) <= 16 ? 2 : 1);
            if (!redraw) region(19, 27, 202, 81);
        }
        footer(preview ? "ANY KEY Return to settings" : "ANY KEY Main menu", !known && !preview ? "TAB Set clock" : nullptr);
        if (!redraw) region(0, 119, Width, 16);
    }
    if (cyber && (changed & WidgetsChanged)) {
        background(frame, style, 0, 72, Width, 35);
        const char* labels[] = {"TIMER", "STOPWATCH", "ALARM", "PENDING"};
        const char* values[] = {view.countdown, view.stopwatch, view.alarm, view.pending ? "ALERT" : ""};
        int visible = 0;
        for (auto item : values) if (*item) ++visible;
        if (visible) {
            const int stride = 228 / visible;
            int x = 6;
            for (unsigned i = 0; i < 4; ++i) if (*values[i]) {
                const uint16_t signal = i == 3 ? Red : i == 2 ? Pink : i == 0 ? Amber : accent;
                frame.fillRoundRect(x, 77, stride - 3, 24, 3, Tile);
                frame.drawFastHLine(x + 2, 78, stride - 7, signal);
                text(labels[i], x + 3, 83, signal);
                text(values[i], x + 3, 93, White);
                x += stride;
            }
        }
        if (!redraw) region(0, 72, Width, 35);
    }
    if (changed & StatusChanged) {
        frame.fillRect(162, 0, 78, 19, Void);
        if (prefs.battery) {
            const auto ink = cellColor(view.battery);
            char charge[12];
            if (view.battery.percentage < 0) strcpy(charge, "--%");
            else snprintf(charge, sizeof(charge), "%s%u%%", view.battery.glyph == BatteryGlyph::EstimatedBolt ? "~" : "", unsigned(view.battery.percentage));
            right(charge, 208, 7, ink);
            frame.drawRect(212, 5, 20, 10, ink);
            frame.fillRect(232, 8, 2, 4, ink);
            for (int i = 0; i < BatterySegments; ++i)
                frame.fillRect(214 + 2 * i, 7, 1, 6, i < view.battery.segments ? ink : Tile);
            if (view.battery.glyph == BatteryGlyph::Bolt || view.battery.glyph == BatteryGlyph::EstimatedBolt) {
                frame.fillTriangle(224, 3, 218, 11, 222, 11, White);
                frame.fillTriangle(221, 16, 227, 8, 222, 8, White);
            } else if (view.battery.glyph == BatteryGlyph::Plug) text("EXT", 163, 7, Cyan);
            else if (view.battery.glyph == BatteryGlyph::Full) text("FULL", 163, 7, Green);
        }
        background(frame, style, 0, 108, Width, 11);
        if (prefs.sd) {
            char card[18] = "SD --";
            if (view.card && cyber) {
                char bytes[13];
                freeLabel(bytes, sizeof(bytes), view.cardFree);
                snprintf(card, sizeof(card), "SD %s", bytes);
            } else if (view.card) strcpy(card, "SD READY");
            text(card, 8, 110, view.card ? Green : Slate);
        }
        if (prefs.network) {
            const bool connected = view.wifi == WifiState::Connected;
            for (int i = 0; i < 4; ++i)
                frame.fillRect(92 + i * 3, 117 - (i + 1) * 2, 2, (i + 1) * 2, connected && i < view.wifiBars ? Cyan : Line);
            text(shortLink(view.wifi, view.trusted), 108, 110, view.trusted ? Green : connected ? Cyan : Slate);
        }
        if (prefs.quick) right(view.quick ? "CAPTURE READY" : "CAPTURE --", 232, 110, view.quick ? Cyan : Slate);
        if (!redraw) { region(162, 0, 78, 19); region(0, 108, Width, 11); }
    }
    if (redraw) present();
}

}
