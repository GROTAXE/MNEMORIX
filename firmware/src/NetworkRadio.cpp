#include "Network.h"

#ifdef MNX_RADIO_TEST
#include "RadioSdk.h"
#else
#include <Arduino.h>
#include <esp_event.h>
#include <esp_netif.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <esp_wifi_default.h>
#include <freertos/queue.h>
#endif
#include <algorithm>
#include <atomic>
#include <cstring>

namespace mnx {
namespace {
// Only the worker below may call esp_wifi_*. Callbacks copy facts, never start work.
enum class Event : uint8_t { StaStart, StaStop, ApStart, ApStop, Scan, Associated, Disconnected, GotIp, LostIp };
struct Notice {
    Event kind;
    uint32_t value = 0;
    esp_netif_t* interface = nullptr;
    uint8_t bssid[6] = {};
};
QueueHandle_t events = nullptr;
std::atomic<bool> forceOff{true}, audioBusy{false}, overflow{false};
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
RadioRequest next;
bool queued = false, mustStop = false, unread = false;
uint32_t stopId = 0;
WifiStatus report;
char accessPointSecret[64] = {};

void event(void*, esp_event_base_t base, int32_t id, void* data) {
    Notice n{};
    if (base == WIFI_EVENT) {
        switch (id) {
            case WIFI_EVENT_STA_START: n.kind = Event::StaStart; break;
            case WIFI_EVENT_STA_STOP: n.kind = Event::StaStop; break;
            case WIFI_EVENT_AP_START: n.kind = Event::ApStart; break;
            case WIFI_EVENT_AP_STOP: n.kind = Event::ApStop; break;
            case WIFI_EVENT_SCAN_DONE:
                n.kind = Event::Scan;
                n.value = static_cast<wifi_event_sta_scan_done_t*>(data)->status;
                break;
            case WIFI_EVENT_STA_CONNECTED:
                n.kind = Event::Associated;
                memcpy(n.bssid, static_cast<wifi_event_sta_connected_t*>(data)->bssid, 6);
                break;
            case WIFI_EVENT_STA_DISCONNECTED: {
                const auto* lost = static_cast<wifi_event_sta_disconnected_t*>(data);
                n.kind = Event::Disconnected;
                n.value = lost->reason;
                memcpy(n.bssid, lost->bssid, 6);
                break;
            }
            default: return;
        }
    } else if (id == IP_EVENT_STA_GOT_IP) {
        const auto* lease = static_cast<ip_event_got_ip_t*>(data);
        n.kind = Event::GotIp;
        n.interface = lease->esp_netif;
        n.value = lease->ip_info.ip.addr;
    } else if (id == IP_EVENT_STA_LOST_IP) n.kind = Event::LostIp;
    else return;
    if (!xQueueSend(events, &n, 0)) overflow = true;
}

WifiIdentity identityFor(const wifi_ap_record_t& ap) {
    WifiIdentity identity;
    switch (ap.authmode) {
        case WIFI_AUTH_OPEN: identity.security = WifiSecurity::Open; break;
        case WIFI_AUTH_WPA2_PSK: identity.security = WifiSecurity::Wpa2; break;
        case WIFI_AUTH_WPA3_PSK: identity.security = WifiSecurity::Wpa3; break;
        case WIFI_AUTH_WPA2_WPA3_PSK: identity.security = WifiSecurity::Mixed; break;
        default: identity.security = WifiSecurity::Unsupported;
    }
    // Preserve the actual octets of scanned names (including UTF-8 phone names).
    memcpy(identity.ssid, ap.ssid, sizeof(identity.ssid) - 1);
    if (!validWifiName(identity.ssid)) {
        strcpy(identity.ssid, "<binary>");
        identity.security = WifiSecurity::Unsupported;
    }
    memcpy(identity.bssid, ap.bssid, 6);
    return identity;
}

NetError reasonError(int reason) {
    switch (reason) {
        case WIFI_REASON_NO_AP_FOUND: return NetError::Missing;
        case WIFI_REASON_AUTH_FAIL: case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_HANDSHAKE_TIMEOUT: case WIFI_REASON_AUTH_EXPIRE:
        case WIFI_REASON_NOT_AUTHED: case WIFI_REASON_MIC_FAILURE: return NetError::Auth;
        case WIFI_REASON_ASSOC_FAIL: case WIFI_REASON_ASSOC_EXPIRE:
        case WIFI_REASON_ASSOC_TOOMANY: case WIFI_REASON_CONNECTION_FAIL: return NetError::Association;
        case WIFI_REASON_AKMP_INVALID: case WIFI_REASON_CIPHER_SUITE_REJECTED: return NetError::Security;
        default: return NetError::Lost;
    }
}

class Radio {
public:
    void step();
private:
    WifiStatus status;
    WifiIdentity target;
    esp_netif_t* sta = nullptr;
    esp_netif_t* ap = nullptr;
    bool stack = false, loop = false, wifiEvents = false, ipEvents = false;
    bool driver = false, running = false, isAp = false, cleanup = false;
    uint32_t deadline = 0, lastSample = 0, retryAt = 0;
    void publish(WifiState state, NetError error = NetError::None);
    bool ok(const char* operation, esp_err_t result);
    bool waitFor(Event expected);
    bool init();
    bool start(bool accessPoint, const RadioRequest& request);
    bool setupAp(const RadioRequest& request);
    void clearLink();
    bool stopDriver(bool release);
    void shutdown(NetError error);
    void dispatch(const RadioRequest& request);
    void join(const RadioRequest& request);
    void check();
    void failed(NetError error);
    void finishScan(NetError error);
    bool station(bool* mismatch = nullptr);
    bool lease(uint32_t address);
};

void Radio::publish(WifiState state, NetError error) {
    if (!status.historyCount || status.state != state || status.error != error) {
        if (status.historyCount == 8) {
            memmove(status.history, status.history + 1, 7 * sizeof(RadioTransition));
            --status.historyCount;
        }
        auto& t = status.history[status.historyCount++];
        t.at = millis();
        t.state = state;
        t.error = error;
        t.operation = status.operation;
        t.sdk = status.sdk;
        t.reason = status.reason;
    }
    status.state = state;
    status.error = error;
    ++status.generation;
    portENTER_CRITICAL(&lock);
    report = status;
    unread = true;
    portEXIT_CRITICAL(&lock);
}

bool Radio::ok(const char* operation, esp_err_t result) {
    if (result == ESP_OK) return true;
    status.operation = operation;
    status.sdk = result;
    return false;
}

// Only the worker waits. Default NETIF handlers are registered before ours.
// Each STOP/START pair fences the preceding connection and its queued events.
bool Radio::waitFor(Event expected) {
    const uint32_t until = millis() + 2500;
    Notice n{};
    for (;;) {
        const int32_t remaining = int32_t(until - millis());
        if (remaining <= 0 || !xQueueReceive(events, &n, pdMS_TO_TICKS(remaining))) break;
        if (n.kind == expected) return true;
    }
    return ok("event timeout", ESP_ERR_TIMEOUT);
}

bool Radio::init() {
    if (driver) return true;
    if (!stack && !(stack = ok("netif init", esp_netif_init()))) return false;
    if (!loop) {
        const auto result = esp_event_loop_create_default();
        if (result != ESP_ERR_INVALID_STATE && !ok("event loop", result)) return false;
        loop = true;
    }
    // Keep two stable interface handles and one set of callbacks across driver
    // lifetimes. The SDK convenience creators assert on allocation failure.
    if (!sta) {
        esp_netif_config_t cfg = ESP_NETIF_DEFAULT_WIFI_STA();
        sta = esp_netif_new(&cfg);
        if (!sta) return ok("STA netif", ESP_ERR_NO_MEM);
        if (!ok("attach STA", esp_netif_attach_wifi_station(sta))) {
            esp_netif_destroy(sta); sta = nullptr; return false;
        }
    }
    if (!ap) {
        esp_netif_config_t cfg = ESP_NETIF_DEFAULT_WIFI_AP();
        ap = esp_netif_new(&cfg);
        if (!ap) return ok("AP netif", ESP_ERR_NO_MEM);
        if (!ok("attach AP", esp_netif_attach_wifi_ap(ap))) {
            esp_netif_destroy(ap); ap = nullptr; return false;
        }
    }
    if (!wifiEvents) {
        if (!ok("STA handlers", esp_wifi_set_default_wifi_sta_handlers())
            || !ok("AP handlers", esp_wifi_set_default_wifi_ap_handlers())
            || !ok("Wi-Fi events", esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, event, nullptr))) return false;
        wifiEvents = true;
    }
    if (!ipEvents) {
        if (!ok("IP events", esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, event, nullptr))) return false;
        ipEvents = true;
    }
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    config.nvs_enable = 0;
    if (!ok("driver init", esp_wifi_init(&config))) return false;
    driver = true;
    return ok("RAM storage", esp_wifi_set_storage(WIFI_STORAGE_RAM));
}

bool Radio::start(bool accessPoint, const RadioRequest& request) {
    if (forceOff || audioBusy || !init()) return false;
    isAp = accessPoint;
    const auto wanted = isAp ? WIFI_MODE_AP : WIFI_MODE_STA;
    wifi_mode_t actual = WIFI_MODE_NULL;
    if (!ok("set mode", esp_wifi_set_mode(wanted)) || !ok("get mode", esp_wifi_get_mode(&actual))) return false;
    if (actual != wanted) return ok("mode mismatch", ESP_ERR_INVALID_STATE);
    if (isAp) {
        if (!setupAp(request)) return false;
    } else {
        wifi_config_t clear{};
        if (!ok("clear STA", esp_wifi_set_config(WIFI_IF_STA, &clear))) return false;
    }
    xQueueReset(events);
    overflow = false;
    if (forceOff || audioBusy || !ok("start", esp_wifi_start())) return false;
    running = true;
    if (!waitFor(isAp ? Event::ApStart : Event::StaStart)
        || !ok("running mode", esp_wifi_get_mode(&actual))) return false;
    if (actual != wanted) return ok("mode mismatch", ESP_ERR_INVALID_STATE);
    status.started = true;
    if (!isAp) return ok("STA MAC", esp_wifi_get_mac(WIFI_IF_STA, status.mac));
    esp_netif_ip_info_t ip{};
    if (!esp_netif_is_netif_up(ap)) return ok("AP down", ESP_ERR_INVALID_STATE);
    const auto result = esp_netif_dhcps_start(ap);
    if (result != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STARTED && !ok("DHCP server", result)) return false;
    if (!ok("AP IP", esp_netif_get_ip_info(ap, &ip))) return false;
    if (ip.ip.addr != __builtin_bswap32(request.ap.ip)) return ok("AP IP mismatch", ESP_ERR_INVALID_STATE);
    status.ip = ip.ip.addr;
    status.current = request.target;
    status.channel = request.ap.channel;
    status.startedAt = lastSample = millis();
    return true;
}

bool Radio::setupAp(const RadioRequest& request) {
    const auto& options = request.ap;
    wifi_config_t config{};
    config.ap.ssid_len = strlen(request.target.ssid);
    memcpy(config.ap.ssid, request.target.ssid, config.ap.ssid_len);
    memcpy(config.ap.password, request.secret, sizeof(config.ap.password));
    config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    config.ap.channel = options.channel;
    config.ap.max_connection = options.clients;
    config.ap.beacon_interval = 100;
    const auto result = esp_wifi_set_config(WIFI_IF_AP, &config);
    wipeSecret(reinterpret_cast<char*>(config.ap.password), sizeof(config.ap.password));
    if (!ok("AP config", result)) return false;
    esp_netif_ip_info_t ip{};
    ip.ip.addr = ip.gw.addr = __builtin_bswap32(options.ip);
    ip.netmask.addr = __builtin_bswap32(0xffffff00);
    const auto stopped = esp_netif_dhcps_stop(ap);
    if (stopped != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED && !ok("stop DHCP", stopped)) return false;
    uint32_t minutes = options.leaseMinutes;
    uint8_t offerDns = 1;
    esp_netif_dns_info_t dns{};
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    dns.ip.u_addr.ip4.addr = ip.ip.addr;
    return ok("set AP IP", esp_netif_set_ip_info(ap, &ip))
        && ok("set AP DNS", esp_netif_set_dns_info(ap, ESP_NETIF_DNS_MAIN, &dns))
        && ok("DNS offer", esp_netif_dhcps_option(ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offerDns, sizeof(offerDns)))
        && ok("DHCP lease", esp_netif_dhcps_option(ap, ESP_NETIF_OP_SET, ESP_NETIF_IP_ADDRESS_LEASE_TIME, &minutes, sizeof(minutes)));
}

void Radio::clearLink() {
    status.ip = status.gateway = status.mask = status.dns[0] = status.dns[1] = status.startedAt = 0;
    status.profile = -1;
    status.current = {};
    status.channel = 0;
    status.count = 0;
    status.rssi = -127;
    target = {};
}

bool Radio::stopDriver(bool release) {
    portENTER_CRITICAL(&lock);
    wipeSecret(accessPointSecret, sizeof(accessPointSecret));
    portEXIT_CRITICAL(&lock);
    if (running) {
        if (!isAp) {
            if (status.state == WifiState::Scanning) {
                ok("cancel scan", esp_wifi_scan_stop());
                ok("clear scan", esp_wifi_clear_ap_list());
            }
            if (target.ssid[0]) ok("disconnect", esp_wifi_disconnect());
        }
        clearLink();
        publish(WifiState::Disconnecting);
        const auto result = esp_wifi_stop();
        if (result != ESP_ERR_WIFI_NOT_STARTED && result != ESP_ERR_WIFI_NOT_INIT && !ok("stop", result)) return false;
        running = false;
        if (result == ESP_OK && !waitFor(isAp ? Event::ApStop : Event::StaStop)) return false;
    }
    clearLink();
    if ((sta && esp_netif_is_netif_up(sta)) || (ap && esp_netif_is_netif_up(ap)))
        return ok("interface up", ESP_ERR_INVALID_STATE);
    status.started = false;
    if (release && driver) {
        const auto result = esp_wifi_deinit();
        if (result != ESP_ERR_WIFI_NOT_INIT && !ok("deinit", result)) return false;
        driver = false;
    }
    return true;
}

void Radio::shutdown(NetError error) {
    cleanup = error == NetError::Shutdown || !stopDriver(true);
    if (cleanup) {
        publish(WifiState::Error, NetError::Shutdown);
        retryAt = millis() + 500;
    } else publish(error == NetError::None ? WifiState::Disabled : WifiState::Error, error);
}

void Radio::failed(NetError error) {
    // Drop even a still-pending SDK join, then re-arm as an idle station only
    // when the policy still allows it. A late GOT_IP cannot revive a failed join.
    if (!stopDriver(false)) { shutdown(NetError::Shutdown); return; }
    if (forceOff || audioBusy) { shutdown(NetError::None); return; }
    if (!start(false, RadioRequest{})) { shutdown(NetError::Init); return; }
    publish(WifiState::Error, error);
}

void Radio::join(const RadioRequest& request) {
    target = request.target;
    status.profile = request.profile;
    ++status.attempts;
    publish(WifiState::Connecting);
    wifi_config_t config{};
    auto& s = config.sta;
    memcpy(s.ssid, target.ssid, strlen(target.ssid));
    memcpy(s.password, request.secret, strlen(request.secret));
    s.scan_method = WIFI_ALL_CHANNEL_SCAN;
    s.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    s.threshold.rssi = -127;
    s.threshold.authmode = target.security == WifiSecurity::Open ? WIFI_AUTH_OPEN
        : target.security == WifiSecurity::Wpa3 ? WIFI_AUTH_WPA3_PSK : WIFI_AUTH_WPA2_PSK;
    s.pmf_cfg.capable = true;
    s.pmf_cfg.required = target.security == WifiSecurity::Wpa3;
    s.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    s.bssid_set = hasBssid(target);
    memcpy(s.bssid, target.bssid, 6);
    const auto result = esp_wifi_set_config(WIFI_IF_STA, &config);
    wipeSecret(reinterpret_cast<char*>(s.password), sizeof(s.password));
    if (!ok("STA config", result) || forceOff || audioBusy || !ok("connect", esp_wifi_connect())) {
        failed(result == ESP_ERR_WIFI_PASSWORD ? NetError::Credential : NetError::Init);
        return;
    }
    deadline = millis() + request.timeout * 1000u;
    publish(WifiState::Authenticating);
}

void Radio::dispatch(const RadioRequest& request) {
    status.requestId = request.id;
    status.operation = "--";
    status.sdk = status.reason = 0;
    if (request.command == WifiCommand::Off || forceOff) { shutdown(NetError::None); return; }
    if (running && isAp) { publish(status.state); return; }
    if (audioBusy) { if (!running || !status.ip) shutdown(NetError::None); else publish(status.state); return; }
    if (request.command == WifiCommand::Disconnect && !running) { shutdown(NetError::None); return; }
    if (request.command == WifiCommand::StartAccessPoint) {
        RadioRequest apRequest = request;
        // Generate only while the RF entropy source is active. Do not start a
        // station for a supplied AP key, or let a station join automatically.
        if (!apRequest.secret[0]) {
            if (!running && !start(false, request)) { shutdown(NetError::Init); return; }
            uint8_t bytes[10];
            esp_fill_random(bytes, sizeof(bytes));
            for (unsigned i = 0; i < sizeof(bytes); ++i) snprintf(apRequest.secret + i * 2, 3, "%02x", bytes[i]);
            wipeSecret(reinterpret_cast<char*>(bytes), sizeof(bytes));
        }
        const bool stopped = stopDriver(false);
        publish(WifiState::Starting);
        const bool ready = stopped && start(true, apRequest) && !forceOff && !audioBusy;
        if (ready) {
            portENTER_CRITICAL(&lock);
            memcpy(accessPointSecret, apRequest.secret, sizeof(accessPointSecret));
            portEXIT_CRITICAL(&lock);
        }
        wipeSecret(apRequest.secret, sizeof(apRequest.secret));
        if (ready) publish(WifiState::AccessPoint);
        else shutdown(stopped ? NetError::Init : NetError::Shutdown);
        return;
    }
    const auto command = request.command;
    if (running && (command == WifiCommand::Disconnect || command == WifiCommand::Connect)
        && (target.ssid[0] || status.state == WifiState::Scanning) && !stopDriver(false)) {
        shutdown(NetError::Shutdown); return;
    }
    if (!running) {
        publish(WifiState::Starting);
        if (!start(false, request)) { shutdown(NetError::Init); return; }
        if (command == WifiCommand::On) { publish(WifiState::Idle); return; }
    }
    if (forceOff || audioBusy) { shutdown(NetError::None); return; }
    if (command == WifiCommand::On) { publish(status.state == WifiState::Error ? WifiState::Idle : status.state); return; }
    if (command == WifiCommand::Disconnect) { clearLink(); publish(WifiState::Idle, NetError::Cancel); return; }
    if (command == WifiCommand::Connect) { join(request); return; }
    if (status.state != WifiState::Idle && status.state != WifiState::Connected && status.state != WifiState::Error) {
        publish(status.state);
        return;
    }
    wifi_scan_config_t config{};
    config.show_hidden = true;
    config.scan_time.active.min = 60;
    config.scan_time.active.max = 150;
    status.count = 0;
    if (!ok("scan", esp_wifi_scan_start(&config, false))) {
        publish(status.ip ? WifiState::Connected : WifiState::Error, NetError::Scan);
        return;
    }
    deadline = millis() + 8000;
    publish(WifiState::Scanning);
}

void Radio::finishScan(NetError error) {
    static wifi_ap_record_t found[ScanCapacity];
    uint16_t count = ScanCapacity;
    if (error == NetError::None && !ok("scan results", esp_wifi_scan_get_ap_records(&count, found)))
        error = NetError::Scan;
    if (error != NetError::None) {
        ok("free scan", esp_wifi_clear_ap_list());
        count = 0;
    }
    for (unsigned i = 0; i < count; ++i) {
        status.scans[i].identity = identityFor(found[i]);
        status.scans[i].rssi = found[i].rssi;
        status.scans[i].channel = found[i].primary;
    }
    status.count = count;
    if (status.ip && (!station() || !lease(status.ip))) { failed(NetError::Lost); return; }
    publish(status.ip ? WifiState::Connected : error == NetError::None ? WifiState::Idle : WifiState::Error, error);
}

bool Radio::station(bool* mismatch) {
    wifi_ap_record_t info{};
    if (!ok("STA link", esp_wifi_sta_get_ap_info(&info))) return false;
    auto id = identityFor(info);
    // Hidden APs can suppress the SSID in the beacon record.
    if (!id.ssid[0]) strcpy(id.ssid, target.ssid);
    if (!matchWifi(target, id)) {
        if (mismatch) *mismatch = true;
        return ok("AP identity", ESP_ERR_INVALID_STATE);
    }
    status.rssi = info.rssi;
    status.channel = info.primary;
    status.current = id;
    return true;
}

bool Radio::lease(uint32_t address) {
    esp_netif_ip_info_t ip{};
    if (!address || !esp_netif_is_netif_up(sta) || !ok("STA IP", esp_netif_get_ip_info(sta, &ip))
        || address != ip.ip.addr || !ip.netmask.addr) return false;
    status.ip = ip.ip.addr;
    status.gateway = ip.gw.addr;
    status.mask = ip.netmask.addr;
    for (unsigned i = 0; i < 2; ++i) {
        esp_netif_dns_info_t dns{};
        status.dns[i] = esp_netif_get_dns_info(sta, esp_netif_dns_type_t(i), &dns) == ESP_OK && dns.ip.type == ESP_IPADDR_TYPE_V4
            ? dns.ip.u_addr.ip4.addr : 0;
    }
    return true;
}

void Radio::check() {
    if (overflow.exchange(false)) {
        ok("event queue", ESP_ERR_NO_MEM);
        shutdown(NetError::Init);
        return;
    }
    const uint32_t now = millis();
    Notice n{};
    while (xQueueReceive(events, &n, 0)) {
        if (n.kind == (isAp ? Event::ApStop : Event::StaStop)) {
            running = false;
            shutdown(NetError::Lost);
            return;
        }
        if (isAp) continue;
        if (n.kind == Event::Scan && status.state == WifiState::Scanning) {
            if (n.value) ok("scan event", n.value);
            finishScan(n.value ? NetError::Scan : NetError::None);
            return;
        }
        if (!target.ssid[0]) continue;
        const auto& expected = status.current.ssid[0] ? status.current : target;
        if ((n.kind == Event::Disconnected || n.kind == Event::Associated) && hasBssid(expected)
            && std::any_of(n.bssid, n.bssid + 6, [](uint8_t b) { return b != 0; })
            && memcmp(expected.bssid, n.bssid, 6)) continue;
        if (n.kind == Event::Disconnected) {
            status.reason = n.value;
            failed(reasonError(n.value));
            return;
        }
        if (n.kind == Event::Associated && status.state == WifiState::Authenticating) {
            bool mismatch = false;
            if (!station(&mismatch)) {
                if (mismatch) { failed(NetError::Security); return; }
                // A short-lived association can already be gone by dispatch.
                // Keep draining for the precise disconnect reason or timeout.
                continue;
            }
            publish(WifiState::ObtainingIp);
            esp_netif_dhcp_status_t dhcp{};
            if (!ok("DHCP client", esp_netif_dhcpc_get_status(sta, &dhcp))) {
                failed(NetError::Dhcp); return;
            }
            if (dhcp != ESP_NETIF_DHCP_STARTED) {
                const auto result = esp_netif_dhcpc_start(sta);
                if (result != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STARTED && !ok("start DHCP", result)) {
                    failed(NetError::Dhcp); return;
                }
            }
        } else if (n.kind == Event::GotIp && n.interface == sta && (status.state == WifiState::ObtainingIp || status.ip)) {
            if (!station()) { failed(NetError::Lost); return; }
            const bool first = !status.ip;
            if (!lease(n.value)) continue;
            if (first) status.startedAt = now;
            lastSample = now;
            publish(status.state == WifiState::Scanning ? WifiState::Scanning : WifiState::Connected);
        } else if (n.kind == Event::LostIp && status.ip && !lease(status.ip)) {
            failed(NetError::Dhcp); return;
        }
    }
    if (isAp) {
        if (audioBusy) { shutdown(NetError::None); return; }
        if (now - lastSample < 500) return;
        wifi_sta_list_t clients{};
        if (!esp_netif_is_netif_up(ap) || !ok("AP clients", esp_wifi_ap_get_sta_list(&clients))) {
            shutdown(NetError::Lost); return;
        }
        if (status.count != clients.num) { status.count = clients.num; publish(WifiState::AccessPoint); }
        lastSample = now;
        return;
    }
    const bool scanning = status.state == WifiState::Scanning;
    const bool joining = status.state == WifiState::Authenticating || status.state == WifiState::ObtainingIp;
    if ((scanning || joining) && (audioBusy || int32_t(now - deadline) >= 0)) {
        if (scanning && audioBusy) {
            ok("cancel scan", esp_wifi_scan_stop());
            finishScan(NetError::Cancel);
        } else failed(audioBusy ? NetError::Cancel : status.state == WifiState::ObtainingIp ? NetError::Dhcp : NetError::Timeout);
    } else if (status.ip && now - lastSample >= 1000) {
        lastSample = now;
        if (!station()) failed(NetError::Lost);
        else if (!lease(status.ip)) failed(NetError::Dhcp);
        else publish(status.state);
    }
}

void Radio::step() {
    if (cleanup) {
        if (int32_t(millis() - retryAt) >= 0) shutdown(NetError::None);
        return;
    }
    RadioRequest request;
    portENTER_CRITICAL(&lock);
    const bool available = mustStop || queued;
    if (mustStop) {
        request.id = stopId;
        mustStop = false;
    } else if (queued) {
        request = next;
        wipeSecret(next.secret, sizeof(next.secret));
        queued = false;
    }
    portEXIT_CRITICAL(&lock);
    if (available) {
        dispatch(request);
        wipeSecret(request.secret, sizeof(request.secret));
    }
    if (cleanup) return;
    if (forceOff && driver) shutdown(NetError::None);
    else if (running) check();
}
}

bool submitRadio(RadioRequest& request) {
    if (!events) {
        events = xQueueCreate(16, sizeof(Notice));
        if (!events || xTaskCreatePinnedToCore([](void*) {
            static Radio radio;
            for (;;) { radio.step(); vTaskDelay(pdMS_TO_TICKS(20)); }
        }, "mnx_wifi", 6144, nullptr, 1, nullptr, 0) != pdPASS) {
            if (events) vQueueDelete(events);
            events = nullptr;
            wipeSecret(request.secret, sizeof(request.secret));
            return false;
        }
    }
    portENTER_CRITICAL(&lock);
    wipeSecret(next.secret, sizeof(next.secret));
    queued = request.command != WifiCommand::Off;
    if (queued) next = request;
    else {
        // OFF is a barrier. A subsequent ON cannot overwrite pending teardown.
        forceOff = true;
        mustStop = true;
        stopId = request.id;
    }
    portEXIT_CRITICAL(&lock);
    wipeSecret(request.secret, sizeof(request.secret));
    return true;
}

void radioConstraints(bool off, bool recording) {
    audioBusy = recording;
    if (off && !forceOff.exchange(true)) {
        portENTER_CRITICAL(&lock);
        // Preserve the cause of an already completed failed startup.
        if (queued || report.started || report.state != WifiState::Error) {
            if (queued) { stopId = next.id; queued = false; wipeSecret(next.secret, sizeof(next.secret)); }
            else if (!mustStop) stopId = report.requestId;
            mustStop = true;
        }
        portEXIT_CRITICAL(&lock);
    } else if (!off) forceOff = false;
}

bool readRadio(WifiStatus& status, uint32_t expectedId) {
    portENTER_CRITICAL(&lock);
    const bool available = unread && (report.requestId == expectedId || report.error == NetError::Shutdown);
    if (available) status = report;
    unread = false;
    portEXIT_CRITICAL(&lock);
    return available;
}

bool readAccessPointSecret(char (&secret)[64]) {
    portENTER_CRITICAL(&lock);
    memcpy(secret, accessPointSecret, sizeof(secret));
    wipeSecret(accessPointSecret, sizeof(accessPointSecret));
    portEXIT_CRITICAL(&lock);
    return secret[0];
}
}
