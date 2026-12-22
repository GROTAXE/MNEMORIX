#include "Input.h"
#include <cstring>

namespace mnx {

void DeleteKey::update(bool down, bool typing, uint32_t now, Key& key) {
    if (down && !held) {
        since = now;
        textPress = typing;
        cancelled = false;
        key.back = !typing;
    }
    if (textPress && typing && !cancelled && (down || held)) {
        if (now - since >= DelCancelMs) {
            key.back = true;
            cancelled = true;
        } else if (!down) key.erase = true;
    }
    held = down;
    if (!down) textPress = false;
}

void PasswordCursor::edit(const Key& key, char* text, unsigned limit, bool& cancel, const char*& message) {
    const auto length = strlen(text);
    if (position > length) position = length;
    message = nullptr;
    if (key.tab) {
        if (key.physical.down(ShiftKey)) visible = !visible;
        else cancel = !cancel;
        return;
    }
    const auto& keys = key.physical;
    if (key.erase) {
        if (position) {
            memmove(text + position - 1, text + position, length - position + 1);
            --position;
        }
    } else if (keys.down(FnKey) || keys.down(42)) { // Ctrl + printed arrows
        if ((keys.fresh & keyBit(physicalKey(','))) && position) --position;
        if ((keys.fresh & keyBit(physicalKey('/'))) && position < length) ++position;
        if (keys.fresh & keyBit(physicalKey(';'))) position = 0;
        if (keys.fresh & keyBit(physicalKey('.'))) position = length;
    } else if (key.text >= 32 && key.text <= 126 && !keys.down(43) && !keys.down(44)) {
        if (length >= limit) { message = "Password length limit"; return; }
        memmove(text + position + 1, text + position, length - position + 1);
        text[position++] = key.text;
    }
}

void applyNavigation(Key& key, const CaptureSettings& capture, bool allowShortcuts) {
    constexpr char keys[][4] = {",aj", "/dl", ";wi", ".sk"};
    for (int direction = 0; direction < 4; ++direction) {
        for (const char c : keys[direction]) {
            if (!c) break;
            const auto id = physicalKey(c);
            if (allowShortcuts && capture.claims(id)) continue;
            if (key.physical.fresh & keyBit(id)) {
                if (direction < 2) key.x = direction == 0 ? -1 : 1;
                else key.y = direction == 2 ? -1 : 1;
                key.text = 0;
            }
            break;
        }
    }
}

}
