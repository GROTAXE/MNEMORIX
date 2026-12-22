#pragma once

#include <M5Cardputer.h>
#include "BatteryMonitor.h"
#include "Microphone.h"

namespace mnx {

#if defined(MNX_MMX_BUILD)
constexpr char Version[] = "v0.1.0-dev.25";
constexpr char Build[] = "BUILD #025";
#else
constexpr char Version[] = "v0.1.0-dev.1";
constexpr char Build[] = "BUILD #001";
#endif

struct HardwareCapabilities {
    bool keyboardStandby;
    bool lightSleep;
    bool deepSleep;
    int rgbPin;
    bool rgbSharesBacklight;
    bool btnG0;
};

HardwareCapabilities hardwareCapabilities();
bool writeRgb(uint32_t rgb);
BatteryCapabilities batteryCapabilities();
BatteryReading readBattery();
bool setIdleCpu(bool idle);
bool beginHardware();
enum class SdIssue : uint8_t;
bool mountCard();
void unmountCard();
uint32_t detachCard();
bool syncCard();
bool cardBlock(bool write, uint32_t lba, uint8_t* sector);
SdIssue cardMountError();
int cardMountResult();
void cardSpace(uint64_t& capacity, uint64_t& free);
const char* cardFilesystem();
const char* boardName();
int batteryPercent();

}
