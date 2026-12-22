#include "Ui.h"
#include <cstring>

namespace mnx {

void Ui::passwordEditor(const char* title, const char* input, unsigned limit, unsigned cursor,
                        bool visible, bool cancel, const char* message) {
    auto& frame = *target;
    constexpr uint16_t Cyan = 0x0739, Slate = 0x84b5, White = 0xe73f, Amber = 0xfde8;
    constexpr uint16_t Field = 0x10c5, Selected = 0x1166;
    clear();
    top(title);
    const unsigned length = strlen(input);
    char info[16];
    snprintf(info, sizeof(info), "LEN %u/%u", length, limit);
    text(info, 8, 29, Cyan);
    right(visible ? "SHIFT+TAB Hide password" : "SHIFT+TAB Show password", 232, 29, Slate);
    frame.fillRoundRect(7, 42, 226, 35, 3, Field);
    // 32 fixed-width cells per row. Mark literal spaces without changing them.
    for (unsigned i = 0; i < length; ++i) {
        const int x = 25 + 6 * (i % 32), y = 47 + 15 * (i / 32);
        char glyph[2] = {visible ? input[i] : '*', 0};
        if (glyph[0] == ' ') frame.drawFastHLine(x + 1, y + 6, 3, Amber);
        else text(glyph, x, y, White);
        wipeSecret(glyph, sizeof(glyph));
    }
    const int row = cursor >= 32 ? 1 : 0;
    frame.drawFastVLine(24 + 6 * (cursor - 32 * row), 45 + row * 15, 11, Cyan);
    if (message) centered(message, 81, Amber);
    else centered("CTRL + , /  Move     DEL  Erase", 81, Slate);
    frame.fillRoundRect(38, 95, 72, 17, 3, cancel ? Field : Selected);
    frame.fillRoundRect(130, 95, 72, 17, 3, cancel ? Selected : Field);
    text("SAVE", 62, 100, cancel ? Slate : Cyan);
    text("CANCEL", 148, 100, cancel ? Cyan : Slate);
    footer("TAB Choose  ENTER", "HOLD DEL Cancel");
    present();
}
}
