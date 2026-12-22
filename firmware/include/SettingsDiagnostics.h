#pragma once

#include <cstdint>

namespace mnx {

enum class SettingsEvent : uint8_t {
    Input, SettingsOpen, EditorOpen, ValueChanged, PreviewApplied, SaveBegin, SaveEnd, SaveFailed, Cancel, ScreenExit
};
enum class ConfigOperation : uint8_t { Idle, Read, Validate, Backup, Write, Sync, Publish, Done, Failed };

#ifdef MNX_HOST
inline void beginSettingsDiagnostics() {}
inline void traceSettings(SettingsEvent, unsigned, int, int, uint8_t = 0) {}
inline void traceConfig(ConfigOperation) {}
inline void invalidSetting(const char*, const char*) {}
#else
void beginSettingsDiagnostics();
void traceSettings(SettingsEvent event, unsigned screen, int page, int item, uint8_t action = 0);
void traceConfig(ConfigOperation operation);
void invalidSetting(const char* section, const char* field);
#endif

}
