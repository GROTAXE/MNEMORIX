#pragma once

#include <cstddef>
#include <cstdint>

namespace mnx {

struct MmxSettings {
    char ssid[33] = "MNEMORIX-MEDIA";
    uint32_t ip = 0xc0a80401;
    uint16_t idleSeconds = 300, leaseMinutes = 30;
    uint8_t channel = 6, clients = 1;
    bool memories = true, downloads = false, standby = false;
    bool stopOnExit = true, restoreWifi = true, lowBattery = true;
};

enum class MmxState : uint8_t { Stopped, Indexing, Starting, Ready, Diagnostic, Stopping, Error };

struct MmxStatus {
    MmxState state = MmxState::Stopped;
    const char* error = nullptr;
    unsigned music = 0, memories = 0, clients = 0, streams = 0;
    uint32_t sdKib = 0, httpKib = 0;
    bool limited = false;
};

struct MmxRange { uint32_t first = 0, last = 0; };
bool mmxRange(const char* header, uint32_t size, MmxRange& out);
bool mmxLocalAddress(const char* text, uint32_t& address);
void mmxIpText(uint32_t address, char* out, size_t capacity);
bool mmxSsid(const char* name);
bool mmxPassword(const char* secret);
size_t mmxDns(uint8_t* packet, size_t size, size_t capacity, uint32_t ip);

class Storage;
class MmxServer {
public:
    bool prepare(const MmxSettings& options, const Storage& storage, const char* password, uint32_t now);
    void tick(uint32_t now);
    bool listen(uint32_t now, uint16_t httpPort = 80, uint16_t dnsPort = 53);
    void setPassword(const char* password);
    void close(const char* reason = nullptr);
    void disconnectClients();
    bool savePassword(const char*);
    bool expired(uint32_t now) const;
    const MmxSettings& options() const;
    const MmxStatus& status() const;
    const char* password() const;
};
MmxServer& mmxServer();

}
