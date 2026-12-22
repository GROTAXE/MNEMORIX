#pragma once

#include <cstdint>

namespace mnx {

enum class MenuItem : uint8_t {
    Record, Library, Sync, Network, Settings, About,
    Mmx, Stopwatch, Alarm, Timer, Clock, Rgb,
    Diagnostics, TimeStatus, Alerts, Reactor, Connect, Notes, Radio, Metronome, Count
};

namespace menu {
constexpr int Columns = 3, Rows = 2, PerPage = Columns * Rows;
constexpr int Count = int(MenuItem::Count), Pages = (Count + PerPage - 1) / PerPage;
constexpr int Width = 74, Height = 39, Gap = 3, IconSize = 16;
constexpr int left(int cell) { return 6 + (cell % Columns) * (Width + Gap); }
constexpr int top(int cell) { return 27 + (cell / Columns) * (Height + Gap); }
constexpr int size(int page) { return (page + 1) * PerPage <= Count ? PerPage : Count - page * PerPage; }

inline int navigate(int index, int dx, int dy, int pageStep, bool back) {
    if (index < 0 || index >= Count || back) return 0;
    int page = index / PerPage;
    if (pageStep) return ((page + Pages + pageStep) % Pages) * PerPage;
    int col = index % Columns;
    int row = (index % PerPage) / Columns;
    if (dy) {
        const int other = (row + Rows + dy) % Rows;
        if (other * Columns + col < size(page)) row = other;
    } else if (dx) {
        col += dx;
        if (col < 0 || col >= Columns || row * Columns + col >= size(page)) {
            page = (page + Pages + dx) % Pages;
            if (row * Columns >= size(page)) row = 0;
            const int available = size(page) - row * Columns;
            col = dx < 0 ? (available < Columns ? available : Columns) - 1 : 0;
        }
    }
    return page * PerPage + row * Columns + col;
}
// All modes address the same MenuItem IDs. Sync keeps its informational
// tile in both layouts, but a cold start should focus an actionable item.
constexpr int restored(int id) {
    return id < 0 ? 0 : id >= Count ? Count - 1 : id == int(MenuItem::Sync) ? id - 1 : id;
}

struct Layout {
    bool carousel = false, animate = true, loop = true, labels = true, indicator = true;
    bool remember = false;
    uint8_t center = 64, side = 48, last = 0;
    uint16_t speed = 180;

    void validate() {
        if (center != 56 && center != 60 && center != 64) center = 64;
        if (side != 42 && side != 44 && side != 48) side = 48;
        if (side * 4 > center * 3) side = center == 56 ? 42 : 44;
        if (speed != 100 && speed != 180 && speed != 250) speed = 180;
        last = remember ? restored(last) : 0;
    }
};

// -1 denotes a non-wrapping end cap, never a registry index.
inline int neighbor(int index, int delta, bool loop) {
    const int next = index + delta;
    return loop ? (next + Count) % Count : next < 0 || next >= Count ? -1 : next;
}

struct Motion {
    uint32_t started = 0, lastFrame = 0;
    int direction = 0;
    void cancel() { direction = 0; }
    bool due(uint32_t now, uint16_t duration) const {
        return direction && (now - lastFrame >= 20 || now - started >= duration);
    }
    // Position relative to the committed selection, in 1/256 of a slot.
    int offset(uint32_t now, uint16_t duration) {
        lastFrame = now;
        const uint32_t elapsed = now - started;
        if (!direction || elapsed >= duration) { cancel(); return 0; }
        const int t = int(elapsed * 256 / duration);
        const int eased = (t * t * (768 - 2*t) + 32768) >> 16;
        return direction * (256 - eased);
    }
    int move(const Layout& layout, int index, int dx, int dy, int pageStep, bool back, uint32_t now) {
        if (!layout.carousel || back) {
            cancel();
            return navigate(index, dx, dy, pageStep, back);
        }
        const int step = dx ? dx : pageStep;
        if (!step) return index;
        const int next = neighbor(index, step, layout.loop);
        if (next < 0) return index;
        // Never queue keypresses. Enter dispatches the new ID even on frame zero.
        direction = layout.animate ? step : 0;
        started = lastFrame = now;
        return next;
    }
};


static_assert(left(2) + Width == 234 && top(5) + Height == 108, "Menu margins changed");
}
}
