#pragma once

#include <cstddef>
#include <cstdint>

namespace mnx {

constexpr unsigned WifiCapacity = 20, ScanCapacity = 20;
constexpr size_t WifiNameSize = 33, WifiSecretSize = 65, NetworkHostSize = 121;

enum class WifiSecurity : uint8_t { Open, Wpa2, Mixed, Wpa3, Unsupported };
enum class NetworkPolicy : uint8_t { Offline, Manual, Saved, Trusted };
enum class EndpointMode : uint8_t { Local, Remote, Auto };
enum class WifiState : uint8_t { Disabled, Idle, Scanning, Connecting, Authenticating, ObtainingIp, Connected, Disconnecting, ReconnectWait, Error, AccessPoint, Starting };
enum class NetError : uint8_t { None, Init, Missing, Auth, Timeout, Dhcp, Dns, Server, Tls, Time, Credential, Cancel, Security, Scan, Association, Lost, Shutdown };

struct WifiIdentity {
    char ssid[WifiNameSize] = {};
    WifiSecurity security = WifiSecurity::Wpa2;
    uint8_t bssid[6] = {};
};

struct WifiProfile {
    WifiIdentity identity;
    char name[WifiNameSize] = {};
    uint8_t priority = 5;
    bool hidden = false, autoConnect = false, trusted = false, syncAllowed = false;
    explicit operator bool() const { return identity.ssid[0]; }
};

struct NetworkSettings {
    WifiProfile profiles[WifiCapacity];
    NetworkPolicy policy = NetworkPolicy::Manual;
    bool enabled = false, startup = false, autoConnect = false, reconnect = true, allowOpen = false;
    uint8_t timeout = 15, retryInterval = 10, retryLimit = 3;
    bool standby = false, duringRecording = false, autoOff = true, restore = false, powerSaveOff = true;
    uint16_t idleSeconds = 120;
    char serverName[WifiNameSize] = "MNEMORIX";
    char local[NetworkHostSize + 8] = {}, remote[NetworkHostSize + 8] = {};
    EndpointMode serverMode = EndpointMode::Local;
    uint8_t serverTimeout = 5;
    bool remoteFallback = false;
    static constexpr const char* defaultPool() { return "pool.ntp.org"; }
    char ntp[2][NetworkHostSize] = {"pool.ntp.org", ""};
    bool timeAuto = false, timeOnConnect = true;
    uint16_t timeInterval = 60;
    bool load();
    bool save() const;
};

struct WifiScanEntry {
    WifiIdentity identity;
    int8_t rssi = -127;
    uint8_t channel = 0;
};

struct RadioTransition {
    uint32_t at = 0;
    WifiState state = WifiState::Disabled;
    NetError error = NetError::None;
    int sdk = 0, reason = 0;
    const char* operation = "--";
};

struct WifiStatus {
    uint32_t requestId = 0;
    bool started = false;
    int sdk = 0, reason = 0;
    const char* operation = "--";
    RadioTransition history[8];
    uint8_t historyCount = 0;
    WifiState state = WifiState::Disabled;
    NetError error = NetError::None;
    uint32_t generation = 0, ip = 0, gateway = 0, mask = 0, dns[2] = {}, startedAt = 0;
    uint16_t attempts = 0;
    int8_t rssi = -127;
    int8_t profile = -1;
    uint8_t channel = 0, count = 0, mac[6] = {};
    WifiIdentity current;
    WifiScanEntry scans[ScanCapacity];
};

struct Endpoint { char host[NetworkHostSize] = {}; uint16_t port = 443; };
enum class NetCheck : uint8_t { Waiting, Pass, Fail, Unavailable };
enum class NetJobMode : uint8_t { Probe, Clock };
struct NetJob {
    NetJobMode mode = NetJobMode::Probe;
    Endpoint endpoint[2];
    uint8_t timeout = 5, count = 0;
    bool remote[2] = {};
    int64_t reference = 0;
};
struct NetResult {
    NetError error = NetError::None;
    NetCheck dns = NetCheck::Waiting, tcp = NetCheck::Waiting, tls = NetCheck::Waiting;
    NetCheck https = NetCheck::Waiting, protocol = NetCheck::Waiting;
    int health = 0, capabilities = 0;
    uint32_t verifyFlags = 0;
    char fingerprint[17] = {};
    int64_t epoch = 0;
    uint8_t candidate = 0;
    bool done = false;
};

enum class WifiCommand : uint8_t { On, Off, Scan, Connect, Disconnect, StartAccessPoint };
struct AccessPointRequest {
    uint32_t ip = 0;
    uint16_t leaseMinutes = 0;
    uint8_t channel = 0, clients = 0;
};
struct RadioRequest {
    uint32_t id = 0;
    WifiCommand command = WifiCommand::Off;
    WifiIdentity target;
    char secret[WifiSecretSize] = {};
    int8_t profile = -1;
    uint8_t timeout = 15;
    AccessPointRequest ap;
};

bool submitRadio(RadioRequest& request);
void radioConstraints(bool off, bool recording);
bool readRadio(WifiStatus& status, uint32_t expectedId);
bool readAccessPointSecret(char (&secret)[64]);
bool startNetJob(const NetJob& job);
bool readNetJob(NetResult& result);
void cancelNetJob();
bool validWifiName(const char* name);
bool validateHost(const char* host);
bool parseEndpoint(const char* url, Endpoint& out);
bool compatibleWifi(WifiSecurity requested, WifiSecurity available);
bool matchWifi(const WifiIdentity& saved, const WifiIdentity& seen);
bool hasBssid(const WifiIdentity& id);
bool validateSecret(WifiSecurity security, const char* secret, bool allowOpen);
int preferredWifi(const NetworkSettings& settings, const bool* credentials, const WifiStatus& status, int avoid = -1);
struct NetworkAvailability { bool associated, dhcp, trusted, futureSyncPermitted; };
NetworkAvailability networkAvailability(const NetworkSettings& settings, const WifiStatus& status);
unsigned serverCandidates(const NetworkSettings& settings, Endpoint* endpoints, bool* remote);
unsigned backoffSeconds(unsigned initial, unsigned attempt);
int64_t ntpEpoch(const uint8_t* response, size_t size, const uint8_t* nonce, int64_t reference);
bool certificateTimeValid(int64_t reference, int64_t start, int64_t end);
void wipeSecret(char* secret, size_t size);
const char* wifiSecurityName(WifiSecurity security);
const char* wifiStateName(WifiState state);
const char* networkError(NetError error);

}
