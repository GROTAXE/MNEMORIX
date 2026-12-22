#include "Ui.h"

#include <algorithm>

namespace mnx {
namespace {
constexpr uint16_t rgb565(uint32_t color) {
    return ((color >> 8) & 0xf800) | ((color >> 5) & 0x07e0) | ((color >> 3) & 0x001f);
}
constexpr uint16_t Void = rgb565(0x080b14), Tile = rgb565(0x111a29), Line = rgb565(0x26394d);
constexpr uint16_t Pink = rgb565(0xff318c), Selected = rgb565(0x2d233b), White = rgb565(0xe5eff5);
constexpr uint16_t Slate = rgb565(0x8195a9), Cyan = rgb565(0x00e5cc);
}

void Ui::rgbLibrary(const RgbStudioSettings& studio, int selected) {
    auto& frame = *target;
    clear();
    top(Product);
    text("ANIMATION LIBRARY", 8, 28, Pink);
    icon(Icon::Rgb, 215, 26, Pink);
    constexpr int Count = unsigned(RgbProfile::Count);
    const int first = std::max(0, std::min(selected - 2, Count - 5));
    for (int i = first; i < first + 5; ++i) {
        const int y = 42 + (i - first) * 15;
        frame.fillRoundRect(7, y, 222, 14, 3, i == selected ? Selected : Tile);
        frame.drawRoundRect(7, y, 222, 14, 3, i == selected ? Pink : Line);
        const auto id = RgbProfile(i);
        const auto& p = studio.profiles[i];
        text(rgbProfileName(id), 11, y + 4, !p.enabled ? Slate : i == selected ? Pink : White);
        const auto samples = rgbProfileColors(id, p.rgb, studio.sequences[p.sequence]);
        const int stride = 87 / samples.count;
        for (unsigned j = 0; j < samples.count; ++j)
            frame.fillRect(136 + j * stride, y + 3, stride - 1, 8, rgb565(samples.colors[j]));
    }
    frame.fillRect(233, 42, 2, 73, Line);
    frame.fillRect(233, 42 + 37 * selected / (Count - 1), 2, 36, Pink);
    footer("ENTER Edit  SPACE Preview", "DEL Back");
    present();
}

void Ui::rgbPreview(const char* title, const RgbFrame& view, bool paused, bool redraw, const char* hardware, const char* owner) {
    auto& frame = *target;
    if (redraw) {
        clear();
        top(Product);
        text("RGB PREVIEW", 8, 29, Pink);
        icon(Icon::Rgb, 215, 26, Pink);
        footer("SPACE Pause  ENTER Stop/Run", "DEL Back");
    }
    frame.fillRect(0, 40, 240, 79, Void);
    char loop[20];
    snprintf(loop, sizeof(loop), "LOOP %u", view.loop);
    text(title, 8, 43, White);
    right(paused ? "PAUSED" : view.active ? loop : "STOPPED", 231, 43, Cyan);
    frame.fillRoundRect(8, 55, 224, 29, 4, rgb565(view.active ? view.rgb : 0));
    frame.drawRoundRect(8, 55, 224, 29, 4, Line);
    progressBar(8, 89, 224, 224 * view.progress / 100, Pink);
    text(hardware, 8, 99, Slate);
    char state[28];
    snprintf(state, sizeof(state), "OWNER / %s", owner);
    text(state, 8, 110, Slate);
    if (redraw) present(); else region(0, 40, 240, 79);
}

}
