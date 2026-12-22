#include "Network.h"
#include "Storage.h"

#include <ArduinoJson.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace mnx {
namespace {
#ifdef MNX_NETWORK_DIR
constexpr char Path[] = MNX_NETWORK_DIR "/network.json";
constexpr char Pending[] = MNX_NETWORK_DIR "/network.write";
constexpr char Backup[] = MNX_NETWORK_DIR "/network.bak";
#else
constexpr char Path[] = "/sd/MNEMORIX/CONFIG/network.json";
constexpr char Pending[] = "/sd/MNEMORIX/CONFIG/network.write";
constexpr char Backup[] = "/sd/MNEMORIX/CONFIG/network.bak";
#endif
constexpr size_t MaxSize = 10000;
bool regularOrMissing(const char* path) {
    struct stat status {};
    return stat(path, &status) == 0 ? S_ISREG(status.st_mode) : errno == ENOENT;
}
struct FileReader {
    FILE* file;
    int read() { return fgetc(file); }
    size_t readBytes(char* buffer, size_t count) { return fread(buffer, 1, count, file); }
};
struct FileWriter {
    FILE* file;
    size_t write(uint8_t byte) { return fputc(byte, file) == EOF ? 0 : 1; }
    size_t write(const uint8_t* data, size_t count) { return fwrite(data, 1, count, file); }
};

bool read(const char* path, JsonDocument& out) {
    struct stat status {};
    if (stat(path, &status) || !S_ISREG(status.st_mode) || status.st_size <= 0 || size_t(status.st_size) > MaxSize) return false;
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    FileReader reader{file};
    const auto parsed = deserializeJson(out, reader, DeserializationOption::NestingLimit(5));
    int tail;
    do { tail = fgetc(file); } while (tail == ' ' || tail == '\n' || tail == '\r' || tail == '\t');
    const auto valid = !parsed && !ferror(file) && tail == EOF && out["schema"].is<unsigned>() && out["schema"].as<unsigned>() == 1;
    if (fclose(file) != 0) { out.clear(); return false; }
    if (!valid) out.clear();
    return valid;
}

template <size_t Size>
void field(JsonVariantConst data, char (&target)[Size], bool wifiName = false) {
    const char* text = data.as<const char*>();
    if (!text || strlen(text) >= Size || data.as<JsonString>().size() != strlen(text)) return;
    if (wifiName) { if (!validWifiName(text)) return; }
    else for (const auto* c = text; *c; ++c) if (*c < 32 || *c > 126) return;
    strcpy(target, text);
}

unsigned number(JsonVariantConst data, unsigned fallback, unsigned min, unsigned max) {
    if (!data.is<unsigned>()) return fallback;
    const auto value = data.as<unsigned>();
    return value >= min && value <= max ? value : fallback;
}

bool flag(JsonVariantConst data, bool fallback = false) { return data.is<bool>() ? data.as<bool>() : fallback; }
}

bool NetworkSettings::load() {
    JsonDocument json;
    if (!read(Path, json) && !read(Backup, json) && !read(Pending, json)) return false;
    const JsonVariantConst policyData = json["connection_policy"];
    policy = NetworkPolicy(number(policyData["mode"], 1, 0, 3));
    enabled = flag(policyData["radio"]);
    startup = flag(policyData["startup"]);
    autoConnect = flag(policyData["auto_connect"]);
    reconnect = flag(policyData["reconnect"], true);
    allowOpen = flag(policyData["allow_open"]);
    timeout = number(policyData["timeout"], 15, 5, 60);
    retryInterval = number(policyData["retry_interval"], 10, 5, 60);
    retryLimit = number(policyData["retry_limit"], 3, 0, 10);
    const JsonVariantConst power = json["network_power"];
    standby = flag(power["standby"]);
    duringRecording = flag(power["recording"]);
    autoOff = flag(power["auto_off"], true);
    restore = flag(power["restore"]);
    powerSaveOff = flag(power["power_save_off"], true);
    idleSeconds = number(power["idle_seconds"], 120, 15, 3600);
    const JsonVariantConst server = json["server"];
    field(server["name"], serverName);
    field(server["local"], local);
    field(server["remote"], remote);
    Endpoint endpoint;
    if (*local && !parseEndpoint(local, endpoint)) local[0] = 0;
    if (*remote && !parseEndpoint(remote, endpoint)) remote[0] = 0;
    serverMode = EndpointMode(number(server["mode"], 0, 0, 2));
    serverTimeout = number(server["timeout"], 5, 1, 15);
    remoteFallback = flag(server["remote_fallback"]);
    const JsonVariantConst time = json["network_time"];
    field(time["primary"], ntp[0]);
    field(time["secondary"], ntp[1]);
    for (auto& host : ntp) if (!validateHost(host)) host[0] = 0;
    timeAuto = flag(time["auto"]);
    // Build 022 wrote an empty server list and both switches OFF even on untouched units.
    const bool legacyEmpty = !*ntp[0] && !*ntp[1] && !time["defaults_version"].is<unsigned>();
    if (!*ntp[0] && !*ntp[1]) strcpy(ntp[0], defaultPool());
    timeOnConnect = legacyEmpty || flag(time["on_connect"], true);
    timeInterval = number(time["interval_minutes"], 60, 5, 1440);
    for (auto node : json["wifi_profiles"].as<JsonArrayConst>()) {
        const auto slot = number(node["slot"], WifiCapacity, 0, WifiCapacity - 1);
        if (slot >= WifiCapacity || profiles[slot]) continue;
        auto& p = profiles[slot];
        field(node["ssid"], p.identity.ssid, true);
        if (!p) continue;
        field(node["name"], p.name, true);
        if (!*p.name) strcpy(p.name, p.identity.ssid);
        p.identity.security = WifiSecurity(number(node["security"], 4, 0, 4));
        auto address = node["bssid"].as<JsonArrayConst>();
        bool valid = address.size() == 6;
        for (unsigned i = 0; i < 6 && valid; ++i) valid = number(address[i], 256, 0, 255) < 256;
        if (valid) for (unsigned i = 0; i < 6; ++i) p.identity.bssid[i] = address[i].as<uint8_t>();
        p.priority = number(node["priority"], 5, 0, 9);
        p.hidden = flag(node["hidden"]);
        p.autoConnect = flag(node["auto"]);
        p.trusted = flag(node["trusted"]);
        p.syncAllowed = p.trusted && flag(node["future_sync"]);
    }
    return true;
}

bool NetworkSettings::save() const {
    JsonDocument json;
    json["schema"] = 1;
    auto p = json["connection_policy"].to<JsonObject>();
    p["radio"] = enabled; p["mode"] = unsigned(policy); p["startup"] = startup;
    p["auto_connect"] = autoConnect; p["reconnect"] = reconnect; p["allow_open"] = allowOpen;
    p["timeout"] = timeout; p["retry_interval"] = retryInterval; p["retry_limit"] = retryLimit;
    auto power = json["network_power"].to<JsonObject>();
    power["standby"] = standby; power["recording"] = duringRecording; power["auto_off"] = autoOff;
    power["restore"] = restore; power["power_save_off"] = powerSaveOff; power["idle_seconds"] = idleSeconds;
    auto server = json["server"].to<JsonObject>();
    server["name"] = serverName; server["local"] = local; server["remote"] = remote;
    server["mode"] = unsigned(serverMode); server["timeout"] = serverTimeout; server["remote_fallback"] = remoteFallback;
    auto time = json["network_time"].to<JsonObject>();
    time["defaults_version"] = 1;
    time["primary"] = ntp[0]; time["secondary"] = ntp[1]; time["auto"] = timeAuto;
    time["on_connect"] = timeOnConnect; time["interval_minutes"] = timeInterval;
    auto entries = json["wifi_profiles"].to<JsonArray>();
    for (unsigned slot = 0; slot < WifiCapacity; ++slot) {
        const auto& profile = profiles[slot];
        if (!profile) continue;
        auto fields = entries.add<JsonObject>();
        fields["slot"] = slot; fields["ssid"] = profile.identity.ssid; fields["name"] = profile.name;
        fields["security"] = unsigned(profile.identity.security);
        fields["priority"] = profile.priority; fields["hidden"] = profile.hidden;
        fields["auto"] = profile.autoConnect; fields["trusted"] = profile.trusted;
        fields["future_sync"] = profile.trusted && profile.syncAllowed;
        if (hasBssid(profile.identity)) {
            auto address = fields["bssid"].to<JsonArray>();
            for (auto byte : profile.identity.bssid) address.add(byte);
        }
    }
    const auto size = measureJson(json);
    if (json.overflowed() || !size || size > MaxSize) return false;
    if (!regularOrMissing(Path) || !regularOrMissing(Pending) || !regularOrMissing(Backup)) return false;
    FILE* file = fopen(Pending, "wb");
    if (!file) return false;
    FileWriter writer{file};
    const bool saved = serializeJson(json, writer) == size && syncFile(file);
    const bool closed = fclose(file) == 0;
    if (!saved || !closed) { unlink(Pending); return false; }
    return replaceFile(Path, Pending, Backup);
}

}
