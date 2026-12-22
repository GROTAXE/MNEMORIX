#include "Ui.h"

namespace mnx {
namespace {
constexpr uint16_t rgb565(uint32_t color) {
    return ((color >> 8) & 0xf800) | ((color >> 5) & 0x07e0) | ((color >> 3) & 0x001f);
}
constexpr auto Cyan = rgb565(0x00e5cc), Pink = rgb565(0xff318c), Green = rgb565(0x67f58b);
constexpr auto Slate = rgb565(0x8195a9), White = rgb565(0xe5eff5), Amber = rgb565(0xffbf40);
constexpr auto Line = rgb565(0x26394d), Tile = rgb565(0x111a29), Teal = rgb565(0x15393b), Violet = rgb565(0x302539);
}

void Ui::mmxHome(const char* status, const char* ssid, uint32_t ip, const MmxStatus& stats, int selection,
    bool active, bool sd, const char* message) {
    auto& frame = *target;
    clear();
    top(Product);
    centered(":MMX PLAYER:", 27, Cyan, 2);
    frame.fillRoundRect(7, 46, 226, 47, 3, Tile);
    frame.drawRoundRect(7, 46, 226, 47, 3, Line);
    text("SERVER", 12, 50, Slate);
    right(status, 228, 50, stats.state == MmxState::Ready ? Green : Amber);
    if (ip) {
        char address[16], url[24];
        mmxIpText(ip, address, sizeof(address));
        snprintf(url, sizeof(url), "http://%s", address);
        text(ssid, 12, 61, White);
        text(url, 12, 71, Cyan);
    } else {
        text(sd ? "SD READY" : "CHECK MICROSD", 12, 65, sd ? Green : Amber);
    }
    char info[35];
    snprintf(info, sizeof(info), "Music %u / Voice %u   %uC / %uS", stats.music, stats.memories, stats.clients, stats.streams);
    text(info, 12, 81, Slate);
    frame.fillRoundRect(7, 98, 109, 18, 3, selection == 0 ? Teal : Tile);
    frame.fillRoundRect(124, 98, 109, 18, 3, selection == 1 ? Violet : Tile);
    frame.drawRoundRect(7, 98, 109, 18, 3, selection == 0 ? Cyan : Line);
    frame.drawRoundRect(124, 98, 109, 18, 3, selection == 1 ? Pink : Line);
    text(active ? "STOP" : "START", active ? 50 : 47, 103, Cyan);
    text("SET", 170, 103, Pink);
    footer(message ? message : "ENTER Select", message ? "" : "DEL Back");
    present();
}

void Ui::mmxQr(const char* payload, const char* caption) {
    auto& frame = *target;
    clear();
    top(Product);
    text(caption, 7, 37, Cyan);
    text("OPEN ON PHONE", 7, 54, Slate);
    frame.qrcode(payload, 134, 23, 94, strlen(payload) > 130 ? 9 : strlen(payload) > 70 ? 5 : 3, true);
    footer("MMX CONNECTION", "DEL Back");
    present();
}

void Ui::mmxPassword(const char* password) {
    clear();
    top(Product);
    text("MMX WI-FI PASSWORD", 8, 34, Cyan);
    const auto size = strlen(password);
    for (size_t i = 0; i < size; i += 28) {
        char part[29];
        snprintf(part, sizeof(part), "%.28s", password + i);
        text(part, 8, 54 + int(i / 28) * 17, White);
    }
    footer("MMX CONNECTION", "DEL Hide");
    present();
}
}
