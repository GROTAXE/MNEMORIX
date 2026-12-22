#pragma once

#include <cstdint>
#include "QuickCapture.h"

namespace mnx {

struct Key {
    PhysicalKeys physical;
    bool g0 = false;
    char text = 0;
    bool enter = false, back = false, erase = false, space = false, tab = false;
    int8_t x = 0, y = 0;
    explicit operator bool() const {
        return text || enter || back || erase || space || tab || x || y;
    }
};

struct PasswordCursor {
    uint8_t position = 0;
    bool visible = true;
    void edit(const Key& key, char* text, unsigned limit, bool& cancel, const char*& message);
};

constexpr uint32_t DelCancelMs = 650;

class DeleteKey {
public:
    void update(bool down, bool typing, uint32_t now, Key& key);
private:
    uint32_t since = 0;
    bool held = false, textPress = false, cancelled = false;
};

void applyNavigation(Key& key, const CaptureSettings& capture, bool allowShortcuts);
Key pollInput(bool typing);

}
