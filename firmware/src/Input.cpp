#include "Input.h"
#include "Hal.h"

namespace mnx {

Key pollInput(bool typing) {
    static uint64_t previous = 0;
    static DeleteKey del;
    M5Cardputer.update();
    auto& kb = M5Cardputer.Keyboard;
    Key key;
    // BtnA is active-high at the SDK level. Keep it out of text, navigation and ordinary wake.
    key.g0 = M5Cardputer.BtnA.isPressed();
    for (const auto& point : kb.keyList()) {
        if (point.x >= 0 && point.x < 14 && point.y >= 0 && point.y < 4)
            key.physical.held |= keyBit(point.y * 14 + point.x);
    }
    const auto held = key.physical.held;
    const auto fresh = key.physical.fresh = held & ~previous;
    previous = held;
    del.update(key.physical.down(DelKey), typing, millis(), key);
    key.enter = fresh & keyBit(EnterKey);
    key.tab = fresh & keyBit(TabKey);
    const bool fn = key.physical.down(FnKey);
    if (fresh & 1 && (fn || !typing)) {
        key.back = true;
        return key;
    }
    const bool shift = key.physical.down(ShiftKey);
    for (const auto& point : kb.keyList()) {
        if (point.x < 0 || point.x >= 14 || point.y < 0 || point.y >= 4
            || !(fresh & keyBit(point.y * 14 + point.x))) continue;
        // The library represents Del/Tab/Enter as HID 0x2a/0x2b/0x28,
        // which also look like printable ASCII. Filter by physical position.
        const auto id = point.y * 14 + point.x;
        if (keyCharacter(id) < 32) continue;
        const auto value = kb.getKeyValue(point);
        if (!typing && fn && value.value_first >= 'a' && value.value_first <= 'z') continue;
        const bool letter = value.value_first >= 'a' && value.value_first <= 'z';
        const char c = (shift != (letter && kb.capslocked())) ? value.value_second : value.value_first;
        if (c >= 32 && c <= 126) key.text = c;
    }
    key.space = key.text == ' ';
    return key;
}

}
