#include "Network.h"
#include "Clock.h"

#include <algorithm>
#include <cstring>

namespace mnx {
namespace {
bool alnum(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool hex(char c) { return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
}

bool validateHost(const char* host) {
    if (!host || !*host || strlen(host) >= NetworkHostSize) return false;
    unsigned length = 0;
    for (const char* p = host; ; ++p) {
        if (*p == '.' || !*p) {
            if (!length || length > 63 || !alnum(p[-1])) return false;
            if (!*p) return true;
            length = 0;
        } else {
            if (!alnum(*p) && (*p != '-' || !length)) return false;
            ++length;
        }
    }
}

bool parseEndpoint(const char* url, Endpoint& out) {
    constexpr char scheme[] = "https://";
    if (!url || strncmp(url, scheme, sizeof(scheme) - 1)) return false;
    const auto* host = url + sizeof(scheme) - 1;
    const auto size = strcspn(host, ":/");
    if (size >= NetworkHostSize) return false;
    Endpoint candidate;
    memcpy(candidate.host, host, size);
    if (!validateHost(candidate.host)) return false;
    const auto* tail = host + size;
    if (*tail == ':') {
        uint32_t port = 0;
        if (!digit(*++tail)) return false;
        for (; digit(*tail); ++tail) {
            port = 10 * port + (*tail - '0');
            if (port > 65535) return false;
        }
        if (!port) return false;
        candidate.port = port;
    }
    if (*tail && strcmp(tail, "/")) return false;
    out = candidate;
    return true;
}

// Preserve printable UTF-8 from scanned hotspots across profile saves.
// Empty names are allowed in scan results only (hidden networks).
bool validWifiName(const char* name) {
    if (!name || strlen(name) >= WifiNameSize) return false;
    auto p = reinterpret_cast<const unsigned char*>(name);
    while (*p) {
        const auto first = *p++;
        if (first < 32 || first == 127) return false;
        if (first < 128) continue;
        if (first < 0xc2 || first > 0xf4) return false;
        if ((first == 0xc2 && *p < 0xa0) || (first == 0xe0 && *p < 0xa0)
            || (first == 0xed && *p >= 0xa0) || (first == 0xf0 && *p < 0x90)
            || (first == 0xf4 && *p >= 0x90)) return false;
        const int trailing = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
        for (int i = 0; i < trailing; ++i) if ((*p++ & 0xc0) != 0x80) return false;
    }
    return true;
}

bool hasBssid(const WifiIdentity& id) {
    for (auto byte : id.bssid) if (byte) return true;
    return false;
}

bool compatibleWifi(WifiSecurity requested, WifiSecurity available) {
    if (requested == WifiSecurity::Unsupported || available == WifiSecurity::Unsupported) return false;
    if (requested == available) return true;
    if (available == WifiSecurity::Mixed) return requested == WifiSecurity::Wpa2 || requested == WifiSecurity::Wpa3;
    return requested == WifiSecurity::Mixed && available == WifiSecurity::Wpa3;
}

bool matchWifi(const WifiIdentity& saved, const WifiIdentity& seen) {
    return !strcmp(saved.ssid, seen.ssid) && compatibleWifi(saved.security, seen.security)
        && (!hasBssid(saved) || !memcmp(saved.bssid, seen.bssid, sizeof(saved.bssid)));
}

bool validateSecret(WifiSecurity security, const char* secret, bool allowOpen) {
    if (security == WifiSecurity::Open) return allowOpen && !*secret;
    if (security == WifiSecurity::Unsupported) return false;
    const size_t size = strlen(secret);
    if (size == 64 && security == WifiSecurity::Wpa2) return std::all_of(secret, secret + size, hex);
    return size >= 8 && size <= 63 && std::all_of(secret, secret + size, [](char c) { return c >= 32 && c <= 126; });
}

int preferredWifi(const NetworkSettings& settings, const bool* credentials, const WifiStatus& status, int avoid) {
    if (settings.policy != NetworkPolicy::Saved && settings.policy != NetworkPolicy::Trusted) return -1;
    int best = -1, bestRssi = -128;
    for (unsigned i = 0; i < WifiCapacity; ++i) {
        const auto& p = settings.profiles[i];
        if (int(i) == avoid || !p || !p.autoConnect || (settings.policy == NetworkPolicy::Trusted && !p.trusted)) continue;
        const auto security = p.identity.security;
        if (security == WifiSecurity::Unsupported || (security == WifiSecurity::Open ? !settings.allowOpen : !credentials[i])) continue;
        int signal = p.hidden ? -127 : -128;
        for (unsigned j = 0; j < status.count; ++j)
            if (matchWifi(p.identity, status.scans[j].identity)) signal = std::max(signal, int(status.scans[j].rssi));
        if (signal == -128) continue;
        if (best < 0 || p.priority > settings.profiles[best].priority
            || (p.priority == settings.profiles[best].priority && signal > bestRssi)) {
            best = i;
            bestRssi = signal;
        }
    }
    return best;
}

NetworkAvailability networkAvailability(const NetworkSettings& settings, const WifiStatus& status) {
    const bool associated = status.state == WifiState::Connected || status.state == WifiState::ObtainingIp
        || (status.state == WifiState::Scanning && status.ip);
    const bool dhcp = associated && status.ip;
    const auto slot = status.profile;
    const bool known = dhcp && slot >= 0 && slot < int(WifiCapacity) && settings.profiles[slot]
        && matchWifi(settings.profiles[slot].identity, status.current);
    const bool trusted = known && settings.profiles[slot].trusted;
    return {associated, dhcp, trusted, trusted && settings.profiles[slot].syncAllowed};
}

unsigned serverCandidates(const NetworkSettings& settings, Endpoint* endpoints, bool* remote) {
    unsigned used = 0;
    if (settings.serverMode != EndpointMode::Remote && parseEndpoint(settings.local, endpoints[used]))
        remote[used++] = false;
    if ((settings.serverMode == EndpointMode::Remote || (settings.serverMode == EndpointMode::Auto && settings.remoteFallback))
        && parseEndpoint(settings.remote, endpoints[used])) remote[used++] = true;
    return used;
}

unsigned backoffSeconds(unsigned initial, unsigned attempt) {
    return std::min(300u, std::min(initial, 300u) << std::min(5u, attempt));
}

int64_t ntpEpoch(const uint8_t* response, size_t size, const uint8_t* nonce, int64_t reference) {
    if (size < 48 || (response[0] >> 6) == 3 || (response[0] & 7) != 4
        || ((response[0] >> 3) & 7) < 3 || ((response[0] >> 3) & 7) > 4
        || !response[1] || response[1] > 15 || memcmp(response + 24, nonce, 8)) return 0;
    uint32_t seconds = 0;
    for (unsigned i = 40; i < 44; ++i) seconds = (seconds << 8) | response[i];
    if (!seconds && !response[44] && !response[45] && !response[46] && !response[47]) return 0;
    int64_t utc = int64_t(seconds) - 2208988800LL;
    if (utc < FirstEpoch) utc += 4294967296LL;
    constexpr int64_t Earliest = 1704067200;
    if (utc < Earliest || utc >= EndEpoch || (reference && (utc < reference - 300 || utc > reference + 300))) return 0;
    return utc;
}

bool certificateTimeValid(int64_t reference, int64_t start, int64_t end) {
    return reference >= FirstEpoch && reference < EndEpoch && start && end && reference >= start && reference <= end;
}

void wipeSecret(char* secret, size_t size) {
    volatile char* bytes = secret;
    while (size--) *bytes++ = 0;
}

const char* wifiSecurityName(WifiSecurity security) {
    constexpr const char* names[] = {"OPEN", "WPA2", "WPA2/3", "WPA3", "UNSUPPORTED"};
    return names[unsigned(security) < 5 ? unsigned(security) : 4];
}

const char* wifiStateName(WifiState state) {
    constexpr const char* names[] = {"OFF", "ON / IDLE", "SCANNING", "CONNECTING", "AUTHENTICATING", "ASSOCIATED / DHCP",
        "CONNECTED / IP", "STOPPING", "RECONNECT WAIT", "ERROR", "MMX ACCESS POINT", "STARTING"};
    return names[unsigned(state) < 12 ? unsigned(state) : 9];
}

const char* networkError(NetError error) {
    constexpr const char* messages[] = {"--", "NET-001 Radio init", "NET-002 No network", "NET-003 Auth failed",
        "NET-004 Timeout", "NET-005 DHCP failed", "NET-006 DNS failed", "NET-007 Server unavailable",
        "NET-008 TLS failed", "NET-009 Check clock", "NET-010 Re-enter password", "NET-011 Cancelled", "NET-012 Security unsupported",
        "NET-013 Scan failed", "NET-014 Association failed", "NET-015 Link lost", "NET-016 Shutdown failed"};
    return messages[unsigned(error) < 17 ? unsigned(error) : 12];
}

}
