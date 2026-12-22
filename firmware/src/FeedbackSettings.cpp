#include "FeedbackSettings.h"

namespace mnx {

const char* displayModeName(DisplayMode mode) {
    constexpr const char* names[] = {"Always On", "Timed", "Keep State", "LED Only"};
    return names[static_cast<unsigned>(mode)];
}

const char* ledColorName(uint8_t palette) {
    constexpr const char* names[] = {"Red", "Cyan", "Amber", "Green", "Blue", "Magenta", "White", "Custom"};
    return names[palette];
}

const char* ledPatternName(LedPattern pattern) {
    constexpr const char* names[] = {"Solid", "Single Flash", "Double Flash", "Triple Flash",
        "Slow Blink", "Fast Blink", "Pulse", "Fade In", "Fade Out", "Off"};
    return names[static_cast<unsigned>(pattern)];
}

const char* ledEventName(LedEvent event) {
    constexpr const char* names[] = {"START LED", "ACTIVE LED", "SAVED LED"};
    return names[static_cast<unsigned>(event)];
}

uint32_t ledColor(const LedEventSettings& event) {
    constexpr uint32_t colors[] = {0xff394f, 0x00e5cc, 0xffbf40, 0x67f58b, 0x448cff, 0xff318c, 0xffffff};
    return event.palette < 7 ? colors[event.palette] : event.custom;
}

const LedEventSettings& LedSettings::event(LedEvent id) const {
    return id == LedEvent::Start ? start : id == LedEvent::Active ? active : saved;
}

LedEventSettings& LedSettings::event(LedEvent id) {
    return id == LedEvent::Start ? start : id == LedEvent::Active ? active : saved;
}

}
