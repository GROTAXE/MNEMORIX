#include "Ui.h"
#include "MainMenu.h"
#include <cstring>
#include <algorithm>

namespace mnx {
namespace {
constexpr uint16_t ink(unsigned c) {
    return ((c >> 8) & 0xf800) | ((c >> 5) & 0x07e0) | (c >> 3 & 31);
}
constexpr auto Cyan = ink(0x00e5cc), Red = ink(0xff394f), Pink = ink(0xff318c);
constexpr auto Green = ink(0x67f58b), Amber = ink(0xffbf40), Slate = ink(0x94a9be);
constexpr auto Violet = ink(0xb080ff);
constexpr auto Line = ink(0x293d54), Normal = ink(0x111a29), Highlight = ink(0x203341);
struct Tile {
    const char* label;
    uint16_t accent;
    uint16_t pixels[menu::IconSize];
};

// Each mask is a 16 x 16 pixel icon. Bit 15 is the left edge.
constexpr Tile tiles[] = {
    {"RECORD", Red, {0x07e0,0x0c30,0x0c30,0x0c30,0x0c30,0x6c36,0x6c36,0x6c36,0x67e6,0x300c,0x1818,0x0ff0,0x0180,0x0180,0x0ff0,0}},
    {"LIBRARY", Cyan, {0,0x7c00,0xc600,0xc3fe,0xc003,0xffff,0xc003,0xc003,0xc003,0xc003,0xc003,0xc003,0xc003,0x7ffe,0,0}},
    {"SYNC (N/A)", Slate, {0,0x07c6,0x1ff6,0x383e,0x301e,0x601e,0x6000,0,0,0x0006,0x7806,0x780c,0x7c1c,0x6ff8,0x63e0,0}},
    {"NETWORK", Cyan, {0,0,0x0ff0,0x3ffc,0x700e,0xc003,0x07e0,0x1ff8,0x381c,0x1008,0x03c0,0x0660,0,0x0180,0x0180,0}},
    {"SETTINGS", Amber, {0x03c0,0x03c0,0x1ff8,0x381c,0x300c,0x33cc,0xe666,0xe426,0xe426,0xe666,0x33cc,0x300c,0x381c,0x1ff8,0x03c0,0x03c0}},
    {"ABOUT", Slate, {0x07e0,0x1818,0x300c,0x6186,0x4182,0xc003,0x8381,0x8181,0x8181,0x8181,0xc3c3,0x4002,0x6006,0x300c,0x1818,0x07e0}},
    {"MMX PLAYER", Pink, {0x07e0,0x1ff8,0x381c,0x6006,0x6006,0xc003,0xc003,0xc003,0xf00f,0xf81f,0xd81b,0xd81b,0xd81b,0xd81b,0x700e,0}},
    {"STOPWATCH", Cyan, {0x07e0,0x0180,0x018c,0x0ff8,0x1818,0x300c,0x6186,0x4182,0x4182,0x4182,0x4002,0x6006,0x300c,0x1818,0x0ff0,0}},
    {"ALARM", Pink, {0x1c38,0x381c,0x67e6,0xcff3,0x1818,0x318c,0x6186,0x6186,0x60c6,0x6066,0x300c,0x1818,0x0ff0,0x1818,0x300c,0}},
    {"TIMER", Amber, {0x3ffc,0x3ffc,0x1008,0x17e8,0x1bd8,0x0db0,0x0660,0x03c0,0x03c0,0x0660,0x0c30,0x1818,0x13c8,0x17e8,0x3ffc,0x3ffc}},
    {"CLOCK", Green, {0x07e0,0x1818,0x300c,0x6186,0x4182,0xc183,0x8181,0x8181,0x8301,0x8601,0xcc03,0x4002,0x6006,0x300c,0x1818,0x07e0}},
    {"RGB STUDIO", Violet, {0x07e0,0x1ff8,0x300c,0x6666,0x4662,0xc003,0x9819,0x9819,0x8001,0xc61e,0x4630,0x6030,0x3018,0x1818,0x0ff0,0x03c0}},
    {"DIAGNOSTICS", Green, {0,0x7ffe,0xc003,0xc003,0xc063,0xc0f3,0xc19b,0xf90f,0xcf03,0xc603,0xc003,0xc003,0x7ffe,0x0180,0x0ff0,0}},
    {"TIME STATUS", Cyan, {0,0x7ffe,0xc003,0xc003,0xc183,0xc183,0xc183,0xc1f3,0xc003,0xc003,0xc003,0x7ffe,0,0x7e7e,0x7e7e,0}},
    {"ALERTS", Amber, {0x0180,0x03c0,0x0ff0,0x1818,0x300c,0x300c,0x300c,0x300c,0x300c,0x300c,0x6006,0x7ffe,0x7ffe,0,0x03c0,0x0180}},
    {"AUDIO REACTOR", Cyan, {0,0x0180,0x0180,0x0198,0x1998,0x1998,0x799e,0xffff,0xffff,0x799e,0x1998,0x1998,0x0198,0x0180,0x0180,0}},
    {"MMX CONNECT", Amber, {0x0180,0x03c0,0x07e0,0x0180,0x018e,0x018e,0x3988,0x3998,0x09b0,0x0de0,0x0780,0x0180,0x03c0,0x03c0,0x0180,0}},
    {"NOTES", Violet, {0,0x3fc0,0x2060,0x2050,0x2078,0x2008,0x2fc8,0x2008,0x2fc8,0x2008,0x2f08,0x2008,0x2008,0x3ff8,0,0}},
    {"RADIO", Amber, {0,0x000c,0x0038,0x00e0,0x0380,0x0e00,0x7ffe,0xc003,0xdfab,0xd1a3,0xd1ab,0xdfa3,0xc003,0x7ffe,0x2004,0}},
    {"METRONOME", Cyan, {0x0380,0x07c0,0x0442,0x0c46,0x0a4c,0x0a58,0x1250,0x1260,0x12c0,0x2348,0x2248,0x27e8,0x4004,0x7ffc,0x7ffc,0}}
};
static_assert(sizeof(tiles) / sizeof(*tiles) == menu::Count, "Each menu item needs artwork");

constexpr auto Background = ink(0x080B14), ScanLine = ink(0x0B101D);
constexpr int Slot = 80, MidY = 64;

uint16_t tint(uint16_t base, uint16_t accent, int weight) {
    const auto mix = [=](int shift, int mask) {
        const int a = (base >> shift) & mask, b = (accent >> shift) & mask;
        return ((a * (256 - weight) + b * weight + 128) >> 8) << shift;
    };
    return mix(11,31) | mix(5,63) | mix(0,31);
}

// Scale the original mask in runs. At 48 and 64 each source pixel covers
// exactly 3x3 and 4x4 pixels. Intermediate frames round to the nearest edge.
void scaledIcon(UiSurface& frame, const Tile& tile, uint16_t color, int cx, int cy, int size) {
    const auto edge = [=](int i) { return (i * size + 8) / menu::IconSize; };
    for (int row = 0; row < menu::IconSize; ++row) {
        const auto mask = tile.pixels[row];
        const int y = edge(row), h = edge(row + 1) - y;
        if (!mask || !h) continue;
        for (int col = 0; col < menu::IconSize;) {
            if (!(mask & (0x8000 >> col))) { ++col; continue; }
            const int x = edge(col);
            do { ++col; } while (col < menu::IconSize && (mask & (0x8000 >> col)));
            if (edge(col) > x)
                frame.fillRect(cx - size/2 + x, cy - size/2 + y, edge(col) - x, h, color);
        }
    }
}
}

void Ui::menuLabel(const char* label, int x, int y, uint16_t color) {
    const int count = strlen(label);
    if (count <= 11) { text(label, x - count*3, y, color); return; }
    char glyph[2] = {};
    for (int i=0; i<count; ++i) {
        glyph[0] = label[i];
        text(glyph, x - (count*5+1)/2 + i*5, y, color);
    }
}

void Ui::home(int selected, CardSpace space, bool preview) {
    auto& frame = *target;
    if (selected < 0 || selected >= menu::Count) selected = 0;
    const int page = selected / menu::PerPage;
    clear();
    top(Product);
    for (int cell = 0; cell < menu::size(page); ++cell) {
        const int index = page * menu::PerPage + cell;
        const auto& item = tiles[index];
        const auto color=index==int(MenuItem::Notes) && !menuCardReady ? Slate : item.accent;
        const int x = menu::left(cell), y = menu::top(cell);
        const bool active = index == selected;
        frame.fillRoundRect(x, y, menu::Width, menu::Height, 4, active ? Highlight : Normal);
        frame.drawRoundRect(x, y, menu::Width, menu::Height, 4, active ? color : Line);
        const int left = x + (menu::Width - menu::IconSize) / 2;
        for (int row = 0; row < menu::IconSize; ++row)
            for (int col = 0; col < menu::IconSize; ++col)
                if (item.pixels[row] & (0x8000 >> col)) frame.drawPixel(left + col, y + 5 + row, color);
        menuLabel(item.label, x + menu::Width/2, y+26, color);
    }

    for (int i = 0; i < menu::Pages; ++i)
        frame.fillCircle(120 + (i - menu::Pages / 2) * 9, 113, 2, i == page ? Cyan : Line);
    char counter[20];
    snprintf(counter, sizeof(counter), "%s Page  %02d/%02d", tabReserved ? "< >" : "TAB", page + 1, menu::Pages);
    char detail[24] = "ENTER Open";
    if (!page) {
        if (space.capacity) snprintf(detail, sizeof(detail), "SD %.2f GB free", space.free / 1000000000.0);
        else strcpy(detail, "SD unavailable");
    }
    if (preview) footer("ENTER Save", "DEL Back");
    else footer(selected == int(MenuItem::Sync) ? "Sync unavailable" : detail, counter);
    present();
}

void Ui::carousel(int selected, const menu::Layout& layout, int offset, bool full, bool preview) {
    auto& frame = *target;
    if (selected < 0 || selected >= menu::Count) selected = 0;
    if (full) {
        clear();
        top(Product);
    } else {
        frame.fillRect(0, 24, 240, 95, Background);
        for (int y = 26; y < 119; y += 4) frame.drawFastHLine(0, y, 240, ScanLine);
    }
    // With only one outgoing/incoming edge slot, no card crosses the LCD
    // boundary. The two moving focus cards always remain fully readable.
    for (int slot = -2; slot <= 2; ++slot) {
        const int pos = 256 * slot + offset;
        const int distance = abs(pos);
        // At the midpoint hand the outer slot to the incoming neighbor.
        if (distance > 384 || (distance == 384 && pos * offset < 0)) continue;
        const int radius = distance <= 256 ? distance * Slot / 256 : Slot + (distance - 256) * 24 / 128;
        const int x = 120 + (pos < 0 ? -radius : radius);
        const int id = menu::neighbor(selected, slot, layout.loop);
        if (id < 0) {
            if (distance <= 256) {
                frame.drawFastHLine(x - 9, MidY, 18, Line);
                if (layout.labels) text(slot < 0 ? "START" : "END", x - (slot < 0 ? 15 : 9), MidY + 9, Slate);
            }
            continue;
        }
        const auto& item = tiles[id];
        const auto color=id==int(MenuItem::Notes) && !menuCardReady ? Slate : item.accent;
        const int focus = std::max(0, 256 - distance);
        const int visibility = std::min(256, 512 - distance);
        const int icon = (layout.side + ((layout.center - layout.side) * focus + 128) / 256) * visibility / 256;
        const int box = icon + 8 * visibility / 256;
        const int left = x - box/2, topY = MidY - box/2;
        frame.fillRoundRect(left, topY, box, box, 4, tint(Normal, Highlight, focus));
        frame.drawRoundRect(left, topY, box, box, 4, tint(Line, color, focus));
        scaledIcon(frame, item, color, x, MidY, icon);
        const int half = std::min(33, int(strlen(item.label)) * 3);
        if (layout.labels && x >= half + 1 && x + half < 240)
            menuLabel(item.label, x, topY + box + 5, tint(Slate, color, focus));
    }
    if (full) {
        char counter[14] = {};
        if (layout.indicator) snprintf(counter, sizeof(counter), "%02d / %02d", selected+1, menu::Count);
        const auto action = selected == int(MenuItem::Sync) ? "SYNC N/A" : "ENTER Open";
        footer(preview ? "ENTER Save" : action, preview ? "DEL Back" : counter);
        if (layout.indicator) {
            for (int i = 0; i < menu::Count; ++i)
                frame.fillCircle(120 + (i - menu::Count/2) * 5, 127, i == selected ? 2 : 1, i == selected ? Cyan : Line);
        }
        present();
    } else region(0, 24, 240, 95);
}
}
