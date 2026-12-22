#include <Arduino.h>
#include <esp_bt.h>
#include <esp_log.h>

// Keep Arduino's app task and board hooks. Launcher owns the shared flash
// configuration; Arduino's default initArduino can erase its NVS on error.
extern "C" void __wrap_initArduino() {
    setCpuFrequencyMhz(F_CPU / 1000000);
    esp_log_level_set("*", static_cast<esp_log_level_t>(CONFIG_LOG_DEFAULT_LEVEL));
#ifndef MNX_MMX_BUILD
    esp_bt_controller_mem_release(ESP_BT_MODE_BTDM);
#endif
    init();
    initVariant();
}

#ifdef MNX_MMX_BUILD
#include <esp_core_dump.h>
// The pinned SDK can persist task stacks, including transient credentials.
// Keep the serial backtrace, but never export RAM to a shared dump partition.
extern "C" void IRAM_ATTR __wrap_esp_core_dump_to_flash(panic_info_t*) {}
#endif
