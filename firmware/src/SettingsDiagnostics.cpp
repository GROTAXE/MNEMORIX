#include "SettingsDiagnostics.h"
#include <Arduino.h>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace mnx {
namespace {

struct Trace {
    uint32_t magic;
    uint32_t checksum;
    uint8_t screen, page, item, action, event, config;
};

constexpr uint32_t Magic = 0x4d4e5806;
RTC_NOINIT_ATTR Trace breadcrumb;
Trace current{};
bool inSettings = false;

uint32_t checksum(const Trace& entry) {
    return Magic ^ (uint32_t(entry.screen) << 24) ^ (uint32_t(entry.page) << 16)
        ^ (uint32_t(entry.item) << 8) ^ entry.action ^ (uint32_t(entry.event) << 20) ^ (uint32_t(entry.config) << 12);
}

void saveBreadcrumb() {
    current.magic = Magic;
    current.checksum = checksum(current);
    breadcrumb = current;
}

const char* resetName(esp_reset_reason_t reason) {
    switch (reason) {
        case ESP_RST_POWERON: return "power-on";
        case ESP_RST_EXT: return "external";
        case ESP_RST_SW: return "software";
        case ESP_RST_PANIC: return "panic";
        case ESP_RST_INT_WDT: return "interrupt-watchdog";
        case ESP_RST_TASK_WDT: return "task-watchdog";
        case ESP_RST_WDT: return "watchdog";
        case ESP_RST_DEEPSLEEP: return "deep-sleep";
        case ESP_RST_BROWNOUT: return "brownout";
        case ESP_RST_SDIO: return "sdio";
        default: return "unknown";
    }
}

void sample(const char* event) {
    Serial.printf("MNX_DIAG %s screen=%u page=%u item=%u key=%u cfg=%u heap=%lu min=%lu largest=%lu stack=%lu\n",
        event, unsigned(current.screen), unsigned(current.page), unsigned(current.item), unsigned(current.action),
        unsigned(current.config), (unsigned long)esp_get_free_heap_size(), (unsigned long)esp_get_minimum_free_heap_size(),
        (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), (unsigned long)uxTaskGetStackHighWaterMark(nullptr));
}
}

void beginSettingsDiagnostics() {
    const auto reason = esp_reset_reason();
    Serial.printf("MNX_DIAG RESET_REASON=%s (%d)\n", resetName(reason), int(reason));
    if (reason != ESP_RST_POWERON && breadcrumb.magic == Magic && breadcrumb.checksum == checksum(breadcrumb)) {
        const auto old = breadcrumb;
        Serial.printf("MNX_DIAG PREVIOUS screen=%u page=%u item=%u key=%u event=%u cfg=%u\n",
            unsigned(old.screen), unsigned(old.page), unsigned(old.item), unsigned(old.action), unsigned(old.event), unsigned(old.config));
    }
    breadcrumb.magic = 0;
    sample("BOOT");
}

void traceSettings(SettingsEvent event, unsigned screen, int page, int item, uint8_t action) {
    static uint32_t lastPreview = 0;
    constexpr const char* names[] = {"INPUT", "SETTINGS_OPEN", "EDITOR_OPEN", "VALUE_CHANGED", "PREVIEW_APPLIED",
        "CONFIG_SAVE_BEGIN", "CONFIG_SAVE_END", "CONFIG_SAVE_FAILED", "EDITOR_CANCEL", "SCREEN_EXIT"};
    if (event == SettingsEvent::SettingsOpen || event == SettingsEvent::EditorOpen || event == SettingsEvent::Input)
        inSettings = true;
    current.screen = screen;
    current.page = page;
    current.item = item;
    if (event == SettingsEvent::Input) current.action = action;
    current.event = unsigned(event);
    saveBreadcrumb();

    const bool preview = event == SettingsEvent::PreviewApplied || event == SettingsEvent::ValueChanged;
    if (preview && millis() - lastPreview < 500) return;
    if (preview) lastPreview = millis();
    if (event != SettingsEvent::Input) sample(names[unsigned(event)]);
    if (event == SettingsEvent::ScreenExit) inSettings = false;
}

void traceConfig(ConfigOperation operation) {
    current.config = unsigned(operation);
    saveBreadcrumb();
    // In particular, keep the operation available if a filesystem call panics before returning.
    if (inSettings && (operation == ConfigOperation::Sync || operation == ConfigOperation::Publish))
        sample("CONFIG_IO");
}

void invalidSetting(const char* section, const char* field) {
    Serial.printf("MNX_DIAG CONFIG_INVALID %s.%s\n", section, field);
}
}
