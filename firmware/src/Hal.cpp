#include "Hal.h"
#include "Storage.h"
#include "RgbAnimation.h"
#include <SD.h>
#include <sd_diskio.h>
#include <esp_vfs_fat.h>
#include <ff.h>
#include <diskio.h>
#include <SPI.h>
#include <esp32-hal-rmt.h>

namespace mnx {

HardwareCapabilities hardwareCapabilities() {
    const auto board = M5.getBoard();
    if (board == m5::board_t::board_M5CardputerADV) return {true, false, false, 21, true, true};
    if (board == m5::board_t::board_M5Cardputer) {
#if defined(MNX_K132_DIRECT_RGB) && MNX_K132_DIRECT_RGB
        return {true, false, false, 21, false, true};
#else
        // The SDK groups K132 and K132-V11. Treat the supply as shared.
        return {true, false, false, 21, true, true};
#endif
    }
    return {false, false, false, -1, false, false};
}

bool writeRgb(uint32_t rgb) {
    static rmt_obj_t* driver = nullptr;
    static rmt_data_t data[24];
    static bool attempted = false;
    if (!attempted) {
        attempted = true;
        const int pin = hardwareCapabilities().rgbPin;
        if (pin >= 0) driver = rmtInit(pin, RMT_TX_MODE, RMT_MEM_64);
        if (driver) rmtSetTick(driver, 100);
    }
    if (!driver) return false;
    const uint32_t grb = rgbToGrb(rgb);
    for (unsigned i = 0; i < 24; ++i) {
        const bool one = grb & (1u << (23 - i));
        data[i].level0 = 1;
        data[i].duration0 = one ? 8 : 4;
        data[i].level1 = 0;
        data[i].duration1 = one ? 4 : 8;
    }
    return rmtWrite(driver, data, 24);
}

BatteryCapabilities batteryCapabilities() {
    const auto board = M5.getBoard();
    // K132 and V1.1 share an SDK board ID. All supported Cardputers expose only battery ADC.
    return {board == m5::board_t::board_M5Cardputer || board == m5::board_t::board_M5CardputerADV, false, false};
}

BatteryReading readBattery() {
    if (!batteryCapabilities().voltage) return BatteryReading{};
    // GPIO10 is the battery ADC. The pinned SDK returns charge_unknown for these boards.
    // The USB data connection provides neither VBUS presence nor a charger status signal.
    return BatteryReading{M5.Power.getBatteryVoltage()};
}

bool setIdleCpu(bool idle) {
    const uint32_t target = idle ? 80 : F_CPU / 1000000;
    return getCpuFrequencyMhz() == target || setCpuFrequencyMhz(target);
}

bool beginHardware() {
    auto config = M5.config();
    config.clear_display = true;
    M5Cardputer.begin(config, true);
    M5Cardputer.Display.setRotation(1);
    M5Cardputer.Mic.end();
    M5Cardputer.Speaker.end();
    return (M5.getBoard() == m5::board_t::board_M5Cardputer || M5.getBoard() == m5::board_t::board_M5CardputerADV)
        && M5Cardputer.Display.width() == 240 && M5Cardputer.Display.height() == 135;
}

namespace {
constexpr uint8_t NoDrive = 0xff;
uint8_t cardDrive = NoDrive;
SdIssue mountIssue = SdIssue::Mount;
int mountResult = 0;
char fatDrive[] = "0:";
FATFS* cardFat = nullptr;
}

#ifdef MNX_MMX_BUILD
// Unregister only FatFs. sdcard_unmount would invalidate the SPI disk too.
uint32_t detachCard() {
    if (!cardFat || cardDrive == NoDrive || sdcard_sector_size(cardDrive) != 512) return 0;
    const auto sectors = sdcard_num_sectors(cardDrive);
    if (!sectors || f_mount(nullptr, fatDrive, 0) != FR_OK || esp_vfs_fat_unregister_path("/sd") != ESP_OK)
        return 0;
    cardFat = nullptr;
    return sectors;
}
bool syncCard() {
    return cardDrive != NoDrive && disk_ioctl(cardDrive, CTRL_SYNC, nullptr) == RES_OK;
}
bool cardBlock(bool write, uint32_t lba, uint8_t* sector) {
    if (cardFat || cardDrive == NoDrive || lba >= sdcard_num_sectors(cardDrive)) return false;
    return write ? sd_write_raw(cardDrive,sector,lba) : sd_read_raw(cardDrive,sector,lba);
}
#endif

void unmountCard() {
    if (cardDrive == NoDrive) return;
    sdcard_unmount(cardDrive);
    if (cardFat) esp_vfs_fat_unregister_path("/sd");
    sdcard_uninit(cardDrive);
    cardFat = nullptr;
    cardDrive = NoDrive;
}

bool mountCard() {
    if (cardDrive != NoDrive) return true;
    const auto board = M5.getBoard();
    mountIssue = SdIssue::Mount;
    mountResult = -1;
    if (board != m5::board_t::board_M5Cardputer && board != m5::board_t::board_M5CardputerADV) return false;
    constexpr int Clock = 40, Miso = 39, Mosi = 14, Select = 12;
    SPI.begin(Clock, Miso, Mosi, Select);
    cardDrive = sdcard_init(Select, &SPI, 10000000);
    if (cardDrive == NoDrive) return false;
    fatDrive[0] = '0' + cardDrive;
    const auto registration = esp_vfs_fat_register("/sd", fatDrive, 5, &cardFat);
    if (registration != ESP_OK) {
        cardFat = nullptr;
        mountResult = registration;
        unmountCard();
        return false;
    }
    const auto result = f_mount(cardFat, fatDrive, 1);
    mountResult = result;
    if (result != FR_OK) {
        if (result == FR_NOT_READY && sdcard_type(cardDrive) == CARD_NONE) mountIssue = SdIssue::NoCard;
        unmountCard();
        return false;
    }
    return true;
}

SdIssue cardMountError() { return mountIssue; }
int cardMountResult() { return mountResult; }

void cardSpace(uint64_t& capacity, uint64_t& free) {
    DWORD clusters = 0;
    FATFS* fs = nullptr;
    if (!cardFat || f_getfree(fatDrive, &clusters, &fs) != FR_OK || !fs || fs->n_fatent < 2) return;
    const uint64_t clusterBytes = uint64_t(fs->csize) * sdcard_sector_size(cardDrive);
    capacity = clusterBytes * (fs->n_fatent - 2);
    free = clusterBytes * clusters;
    if (free > capacity) capacity = free = 0;
}

const char* cardFilesystem() {
    if (!cardFat) return "--";
    switch (cardFat->fs_type) {
        case FS_FAT12: return "FAT12";
        case FS_FAT16: return "FAT16";
        case FS_FAT32: return "FAT32";
        case FS_EXFAT: return "exFAT";
        default: return "Unknown";
    }
}

const char* boardName() {
    switch (M5.getBoard()) {
        case m5::board_t::board_M5Cardputer: return "Cardputer";
        case m5::board_t::board_M5CardputerADV: return "Cardputer ADV";
        default: return "Unknown board";
    }
}

int batteryPercent() {
    const auto board = M5.getBoard();
    if (board != m5::board_t::board_M5Cardputer && board != m5::board_t::board_M5CardputerADV)
        return -1;
    const auto value = M5.Power.getBatteryLevel();
    return value >= 0 && value <= 100 ? value : -1;
}

}
