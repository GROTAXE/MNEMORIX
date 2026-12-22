#include "App.h"

#include <algorithm>
#include <cstring>
#include <memory>

namespace mnx {
namespace {
constexpr const char* HomeRows[] = {"Wi-Fi radio", "Available networks", "Saved networks", "Trusted networks", "Connection policy",
    "Server connection", "Network time", "Network power", "Network diagnostics", "Network security"};
constexpr const char* ProfileRows[] = {"Connect", "SSID", "Name", "Security", "Hidden network", "Pin access point", "Priority",
    "Auto-connect", "Trusted", "Future sync", "Set password", "Save profile", "Forget network", "Last success", "Last error"};
constexpr const char* PolicyRows[] = {"Mode", "Connect at startup", "Auto-connect", "Auto-reconnect", "Allow open networks", "Connect timeout", "Retry interval", "Retry limit"};
constexpr const char* PowerRows[] = {"Wi-Fi in standby", "Wi-Fi during record", "Disconnect in PWR", "Auto shutdown", "Idle seconds", "Restore link"};
constexpr const char* ServerRows[] = {"Server name", "Local HTTPS URL", "Remote HTTPS URL", "Endpoint mode", "Remote fallback", "Timeout (s)", "Run connection test",
    "Association", "IP configuration", "Test endpoint", "DNS", "TCP", "Verified TLS", "HTTPS status", "Capabilities HTTP", "MNX protocol", "Peer SHA-256", "TLS verify flags", "Server auth"};
constexpr const char* TimeRows[] = {"Sync now", "Confirm time for TLS", "Automatic time", "Sync on connection", "Primary NTP", "Secondary NTP", "Interval (min)",
    "Local time zone", "Last accepted UTC", "Time source", "Time quality"};
constexpr const char* DiagnosticRows[] = {"Radio", "SSID", "IP address", "Gateway", "Subnet", "DNS 1", "DNS 2", "Station MAC", "Access point BSSID", "RSSI (dBm)",
    "Channel", "Security", "Connection age (s)", "Attempt count", "Last error", "DNS test", "TLS test", "Reachability", "Time status", "Free heap", "Largest allocation", "SDK operation", "SDK result", "Disconnect reason", "Print transitions"};
constexpr const char* SecurityRows[] = {"Wi-Fi credentials", "TLS protocol", "Local trust anchor", "Remote trust anchor", "Verified time", "Future auth", "Forget all networks"};
constexpr const char* PolicyNames[] = {"OFFLINE", "MANUAL", "AUTO SAVED", "TRUSTED ONLY"};
constexpr const char* ModeNames[] = {"LOCAL ONLY", "REMOTE ONLY", "AUTO"};
constexpr const char* TextNames[] = {"WI-FI PASSWORD", "WI-FI SSID", "PROFILE NAME", "SERVER NAME", "LOCAL HTTPS URL", "REMOTE HTTPS URL", "PRIMARY NTP", "SECONDARY NTP"};
constexpr const char* CheckNames[] = {"--", "PASS", "FAIL", "UNVERIFIED"};

template <size_t N> constexpr int count(const char* const (&)[N]) { return N; }
int stepRange(int value, int move, int low, int high) { return std::max(low, std::min(high, value + move)); }
int cycle(int index, int delta, int size) { return (index + delta + size) % size; }
void value(ControlRow& row, const char* text) { snprintf(row.value, sizeof(row.value), "%s", text); }
// Clip only at UTF-8 boundaries. Radio and profile identity retain every byte.
void nameLabel(char* out, size_t maxBytes, const char* text) {
    auto n = std::min(maxBytes, strlen(text));
    while (n && (uint8_t(text[n]) & 0xc0) == 0x80) --n;
    memcpy(out, text, n);
    out[n] = 0;
}
void yes(ControlRow& row, bool active) { value(row, active ? "ON" : "OFF"); }
void check(ControlRow& row, NetCheck result) { value(row, CheckNames[unsigned(result)]); }
void numeric(ControlRow& row, int n) { snprintf(row.value, sizeof(row.value), "%d", n); }
void ip(ControlRow& row, uint32_t address) {
    if (!address) { value(row, "--"); return; }
    snprintf(row.value, sizeof(row.value), "%u.%u.%u.%u", unsigned(address & 255), unsigned(address >> 8 & 255),
        unsigned(address >> 16 & 255), unsigned(address >> 24));
}
void mac(ControlRow& row, const uint8_t* address) {
    snprintf(row.value, sizeof(row.value), "%02X:%02X:%02X:%02X:%02X:%02X", address[0], address[1], address[2], address[3], address[4], address[5]);
}
void dateLabel(char* out, size_t size, int64_t epoch, int offset = 0) {
    DateTime date;
    if (!epoch || !fromUtc(epoch, offset, date)) { snprintf(out, size, "--"); return; }
    snprintf(out, size, "%04d-%02d-%02d %02d:%02d", date.year, date.month, date.day, date.hour, date.minute);
}
bool terminal(WifiState state) {
    return state == WifiState::Connected || state == WifiState::Idle || state == WifiState::Disabled || state == WifiState::Error;
}
}

bool App::networkEditing() const {
    return screen == Screen::Network && (netPage == NetPage::Text || netPage == NetPage::Confirm || netPage == NetPage::Profile);
}

void App::openNetwork(NetPage page, int row) {
    if (netPage == NetPage::Text && page != NetPage::Text) wipeSecret(netText, sizeof(netText));
    netPage = page;
    netRow = row;
    netLastUse = millis();
    show(Screen::Network);
}

void App::startNetwork() {
    if (storage.directoriesReady()) netSettings.load();
    netLastUse = millis();
    if (netSettings.enabled && netSettings.startup && netSettings.policy != NetworkPolicy::Offline)
        sendNetwork(WifiCommand::On);
}

bool App::saveNetwork() {
    PowerManager::Lease lease(power, PowerOwner::Storage);
    if (!recovering && storage.ready() && netSettings.save()) return true;
    message = "Network settings not saved";
    return false;
}

void App::cancelNetworkServices() {
    if (netJobActive) { cancelNetJob(); netJobDiscard = true; }
    netClockOnConnect = false;
    netTimeCandidate = 0;
    serverResult = {};
    timeResult = {};
}

bool App::draftMatchesProfile() const {
    if (netSlot < 0) return true;
    const auto& id = netSettings.profiles[netSlot].identity;
    const auto& draft = netDraft.identity;
    return !strcmp(id.ssid, draft.ssid) && id.security == draft.security && !memcmp(id.bssid, draft.bssid, 6);
}

bool App::restoreNetwork(int slot) {
    if (netManualDisconnect || netSettings.policy == NetworkPolicy::Offline || session || battery.status().critical) return false;
    if (slot >= 0 && slot < int(WifiCapacity)) {
        const auto& p = netSettings.profiles[slot];
        const bool allowed = netSettings.policy == NetworkPolicy::Manual
            || (netSettings.autoConnect && p.autoConnect && (netSettings.policy != NetworkPolicy::Trusted || p.trusted));
        if (allowed && p && validateSecret(p.identity.security, netSecrets[slot], netSettings.allowOpen))
            return sendNetwork(WifiCommand::Connect, slot, netSecrets[slot]);
    }
    // Restore only the radio if the old profile has no reconnect permission.
    const bool submitted = sendNetwork(WifiCommand::On);
    netRetryAt = 0;
    return submitted;
}

bool App::sendNetwork(WifiCommand command, int profile, const char* secret, bool manual) {
    const bool off = command == WifiCommand::Off;
    const bool disconnect = command == WifiCommand::Disconnect;
    if (off || disconnect) {
        netRetryAt = 0;
        netAutoScan = netResume = mmxRestore = false;
        netAttemptSlot = netLastSlot = -1;
        cancelNetworkServices();
        if (off) netOn = false;
        if (disconnect) netManualDisconnect = true;
    }
    if (mmxActive() || mmxStopping) {
        if (off) { stopMmx(nullptr, true); return true; }
        message = "Stop MMX before using station Wi-Fi";
        return false;
    }
    if (!off && !disconnect) {
        if (netSettings.policy == NetworkPolicy::Offline) { message = "Change OFFLINE policy first"; return false; }
        if (session || battery.status().critical) { message = "Wait for recording or charge"; return false; }
        if (!netOn && (manual || command == WifiCommand::Scan)) { message = "Turn Wi-Fi ON first"; return false; }
    }
    RadioRequest request;
    request.id = netRequest + 1;
    request.command = command;
    request.profile = profile;
    request.timeout = netSettings.timeout;
    if (command == WifiCommand::Connect) {
        request.target = profile < 0 ? netDraft.identity : netSettings.profiles[profile].identity;
        if (manual && profile >= 0 && matchWifi(request.target, selectedAp))
            memcpy(request.target.bssid, selectedAp.bssid, 6);
        if (!request.target.ssid[0]) { message = "Enter a network SSID"; return false; }
        const auto security = request.target.security;
        if (!validateSecret(security, secret, netSettings.allowOpen)) {
            message = security == WifiSecurity::Open ? "Allow OPEN in policy first" : security == WifiSecurity::Unsupported
                ? networkError(NetError::Security) : !*secret ? networkError(NetError::Credential) : "Use 8-63 password characters";
            return false;
        }
        memcpy(request.secret, secret, strlen(secret));
    }
    if (!off && !disconnect) radioConstraints(false, false);
    const bool submitted = submitRadio(request);
    wipeSecret(request.secret, sizeof(request.secret));
    if (!submitted) { message = networkError(NetError::Init); return false; }
    netRequest = request.id;
    if (off || disconnect) return true;
    netOn = true;
    netLastUse = millis();
    netAutoScan = false;
    netRetryAt = 0;
    if (command == WifiCommand::On && netSettings.autoConnect) netRetryAt = netLastUse ? netLastUse : 1;
    if (manual || command == WifiCommand::On) { netManualDisconnect = false; netRetries = 0; }
    if (command == WifiCommand::Connect) {
        cancelNetworkServices();
        netAttemptSlot = profile;
        netLastSlot = -1;
    }
    return true;
}

void App::networkTick(uint32_t now) {
    if (mmxTick(now)) return;
    const bool allowedAuto = netSettings.autoConnect && !netManualDisconnect
        && (netSettings.policy == NetworkPolicy::Saved || netSettings.policy == NetworkPolicy::Trusted);
    const bool standby = power.state() == PowerState::Standby;
    const bool blocked = battery.status().critical || (session && !netSettings.duringRecording)
        || (standby && (!netSettings.standby || netSettings.powerSaveOff));
    if (blocked && !netInhibited && netOn) {
        const bool resume = netSettings.restore && !netManualDisconnect;
        const int slot = netLastSlot;
        sendNetwork(WifiCommand::Off);
        netResume = resume;
        netLastSlot = slot;
    }
    netInhibited = blocked;
    if (!blocked && !session && netResume) {
        netResume = false;
        restoreNetwork(netLastSlot);
    }
    radioConstraints(!netOn || blocked || netSettings.policy == NetworkPolicy::Offline, session);
    if ((session || blocked) && netJobActive) { cancelNetJob(); netJobDiscard = true; }
    if (netOn && netSettings.autoOff && !radioActive() && int32_t(now - netLastUse) >= netSettings.idleSeconds * 1000
        && !netJobActive && !networkEditing() && terminal(netStatus.state) && netStatus.requestId == netRequest)
        sendNetwork(WifiCommand::Off);

    const auto retry = [&]() {
        if (netOn && allowedAuto && netSettings.reconnect && netRetries < netSettings.retryLimit) {
            netRetryAt = now + backoffSeconds(netSettings.retryInterval, netRetries++) * 1000u;
            if (!netRetryAt) netRetryAt = 1;
        }
    };
    const auto old = netStatus.state;
    const auto priorIp = netStatus.ip;
    const bool newCommand = netStatus.requestId != netRequest;
    if (readRadio(netStatus, netRequest)) {
        if (screen == Screen::Network || dashboardVisible()) dirty = true;
        const auto state = netStatus.state;
        if (priorIp && priorIp != netStatus.ip) cancelNetworkServices();
        if (state == WifiState::Disabled || (state == WifiState::Error && !netStatus.started && netStatus.error != NetError::Shutdown)) {
            netOn = false;
            netAutoScan = false;
            netRetryAt = 0;
        }
        if (state == WifiState::Connected && (!priorIp || priorIp != netStatus.ip || (newCommand && old != WifiState::Scanning))) {
            netLastSlot = netStatus.profile;
            if (netLastSlot >= 0) {
                netLastConnection[netLastSlot] = settings.wallTime().utc;
                netLastError[netLastSlot] = NetError::None;
            }
            netLastUse = now;
            netRetries = 0;
            netRetryAt = 0;
            netClockOnConnect = netSettings.timeOnConnect;
        }
        if (state == WifiState::Error && (newCommand || old != WifiState::Error)) {
            netAutoScan = false;
            if (netAttemptSlot >= 0) {
                netLastError[netAttemptSlot] = netStatus.error;
                if (netStatus.error == NetError::Auth || netStatus.error == NetError::Credential)
                    wipeSecret(netSecrets[netAttemptSlot], WifiSecretSize);
            }
            if (netStatus.error != NetError::Auth && netStatus.error != NetError::Credential
                && netStatus.error != NetError::Security && netStatus.error != NetError::Shutdown) retry();
        }
        if (netAutoScan && terminal(state)) {
            netAutoScan = false;
            if (allowedAuto && netOn && !session && !blocked && state == WifiState::Idle && netStatus.error == NetError::None) {
                bool creds[WifiCapacity];
                for (unsigned i = 0; i < WifiCapacity; ++i) creds[i] = netSecrets[i][0];
                const auto next = preferredWifi(netSettings, creds, netStatus);
                if (next < 0 || !sendNetwork(WifiCommand::Connect, next, netSecrets[next])) retry();
            }
        }
    }
    if (netRetryAt && int32_t(now - netRetryAt) >= 0 && !session && !blocked && screen != Screen::Boot && !networkEditing()
        && terminal(netStatus.state) && netStatus.requestId == netRequest) {
        netRetryAt = 0;
        if (netOn && allowedAuto && netStatus.state != WifiState::Connected) netAutoScan = sendNetwork(WifiCommand::Scan);
    }
    NetResult result;
    if (readNetJob(result)) {
        netJobActive = false;
        if (screen == Screen::Network && message && !strcmp(message, "Working in background")) message = nullptr;
        if (netJobDiscard || !netOn || !networkAvailability(netSettings, netStatus).dhcp) { netJobDiscard = false; return; }
        if (netJob == NetJobMode::Probe) serverResult = result;
        else {
            timeResult = result;
            if (result.epoch && !session && !blocked) {
                netTimeCandidate = result.epoch;
                netCandidateAt = now;
                if (screen != Screen::Clock
                    && settings.setNetworkClock(result.epoch)) {
                    saveClock(false);
                    netLastSync = result.epoch;
                    time.clockChanged();
                    dirty = true;
                }
            }
        }
        if (screen == Screen::Network) dirty = true;
    }
    if (!phonePending && netOn && !blocked && !session && !netJobActive && !radioActive() && screen != Screen::Boot && screen != Screen::Clock
        && netStatus.state == WifiState::Connected && (netClockOnConnect || (netSettings.timeAuto && int32_t(now - netNextSync) >= 0))) {
        netClockOnConnect = false;
        netNextSync = now + netSettings.timeInterval * 60000u;
        const char* oldMessage = message;
        startNetworkJob(NetJobMode::Clock);
        message = oldMessage;
    }
    if (netTimeCandidate && now - netCandidateAt > 300000) netTimeCandidate = 0;
}

void App::startNetworkJob(NetJobMode mode) {
    if (mmxActive() || mmxStopping) { message = "Stop MMX before running tests"; return; }
    if (netJobActive || session || battery.status().critical) { message = "Network operation busy"; return; }
    if (!netOn || netRequest != netStatus.requestId || netStatus.state != WifiState::Connected || !netStatus.ip) { message = "Connect Wi-Fi first"; return; }
    NetJob job;
    job.mode = mode;
    job.reference = mode == NetJobMode::Probe ? settings.tlsTime() : 0;
    if (mode == NetJobMode::Probe) {
        job.timeout = netSettings.serverTimeout;
        job.count = serverCandidates(netSettings, job.endpoint, job.remote);
        if (!job.count) { serverResult = {}; message = "SERVER NOT CONFIGURED"; return; }
        if (!job.reference) { serverResult = {}; message = networkError(NetError::Time); return; }
    } else {
        for (const auto& host : netSettings.ntp) {
            if (!validateHost(host)) continue;
            auto& target = job.endpoint[job.count++];
            strcpy(target.host, host);
            target.port = 123;
        }
        if (!job.count) { message = "Configure an NTP server"; return; }
    }
    if (!startNetJob(job)) { message = "Could not start network task"; return; }
    netJobDiscard = false;
    netJobActive = true;
    netJob = mode;
    netLastUse = millis();
    if (mode == NetJobMode::Probe) serverResult = {};
    else timeResult = {};
    message = "Working in background";
}

unsigned App::networkRows(uint8_t* list) const {
    unsigned used = 0;
    if (netPage == NetPage::Scan) {
        if (netStatus.state == WifiState::AccessPoint) return 0;
        for (unsigned i = 0; i < netStatus.count && i < ScanCapacity; ++i) list[used++] = i;
        const auto saved = [&](const WifiIdentity& id) {
            for (const auto& p : netSettings.profiles) if (p && matchWifi(p.identity, id)) return true;
            return false;
        };
        std::sort(list, list + used, [&](int first, int second) {
            const auto& a = netStatus.scans[first];
            const auto& b = netStatus.scans[second];
            if (netSort == 1) return strcmp(a.identity.ssid, b.identity.ssid) < 0;
            if (netSort == 2 && saved(a.identity) != saved(b.identity)) return saved(a.identity);
            return a.rssi > b.rssi;
        });
    } else {
        for (unsigned i = 0; i < WifiCapacity; ++i)
            if (netSettings.profiles[i] && (netPage != NetPage::Trusted || netSettings.profiles[i].trusted)) list[used++] = i;
    }
    return used;
}

void App::editNetworkField(NetField field) {
    netField = field;
    netTextReturn = netPage;
    netTextRow = netRow;
    netTextCancel = false;
    passwordCursor = {};
    const char* initial = "";
    switch (field) {
        case NetField::Ssid: initial = netDraft.identity.ssid; break;
        case NetField::Name: initial = netDraft.name; break;
        case NetField::ServerName: initial = netSettings.serverName; break;
        case NetField::Local: initial = netSettings.local; break;
        case NetField::Remote: initial = netSettings.remote; break;
        case NetField::NtpOne: initial = netSettings.ntp[0]; break;
        case NetField::NtpTwo: initial = netSettings.ntp[1]; break;
        case NetField::Password: break;
    }
    strcpy(netText, initial);
    openNetwork(NetPage::Text);
}

void App::connectNetworkProfile() {
    if (!netOn) { message = "Turn Wi-Fi ON first"; return; }
    if (!draftMatchesProfile()) { message = "Save changed profile first"; return; }
    if (!netDraft) { message = "Enter a network SSID"; return; }
    if (netDraft.identity.security == WifiSecurity::Open) {
        if (!netSettings.allowOpen) { message = "Enable Allow open first"; return; }
        netConfirm = NetConfirm::Open;
        openNetwork(NetPage::Confirm);
        return;
    }
    if (netDraft.identity.security == WifiSecurity::Unsupported) { message = networkError(NetError::Security); return; }
    if (netSlot >= 0 && netSecrets[netSlot][0]) {
        if (sendNetwork(WifiCommand::Connect, netSlot, netSecrets[netSlot], true)) openNetwork(NetPage::Home);
    } else {
        netConnectAfterPassword = true;
        editNetworkField(NetField::Password);
    }
}

void App::handleNetwork(const Key& key) {
    netLastUse = millis();
    const bool action = key.enter || key.x;
    if (action || key.back) message = nullptr;
    const auto menu = [&](int size) { if (key.y) { netRow = cycle(std::min(netRow, size - 1), key.y, size); message = nullptr; } };
    const bool joining = !mmxActive() && netOn && (netStatus.state == WifiState::Connecting
        || netStatus.state == WifiState::Authenticating || netStatus.state == WifiState::ObtainingIp
        || netStatus.state == WifiState::Scanning || netRequest != netStatus.requestId);
    if (key.back && joining && (netPage == NetPage::Home || netPage == NetPage::Scan)) {
        sendNetwork(WifiCommand::Disconnect);
        return;
    }
    if (key.back) {
        switch (netPage) {
            case NetPage::Home:
                if (radioFromNetwork) { radioFromNetwork=false; openRadio(); }
                else show(Screen::Home);
                return;
            case NetPage::Text: netConnectAfterPassword = false; openNetwork(netTextReturn, netTextRow); return;
            case NetPage::Confirm:
                openNetwork(netConfirm == NetConfirm::ForgetAll ? NetPage::Security : netConfirm == NetConfirm::Clock ? NetPage::NetworkTime : NetPage::Profile);
                return;
            case NetPage::Profile: openNetwork(netProfileTrustedList ? NetPage::Trusted : NetPage::Saved); return;
            default: openNetwork(NetPage::Home); return;
        }
    }
    switch (netPage) {
        case NetPage::Home: {
            menu(count(HomeRows) + 1);
            if (!key.enter) return;
            if (netRow == 0) {
                netManualDisconnect = netOn;
                netRetryAt = 0;
                netAutoScan = false;
                if (netOn) sendNetwork(WifiCommand::Off);
                else sendNetwork(WifiCommand::On);
                if (netSettings.enabled != netOn) { netSettings.enabled = netOn; saveNetwork(); }
            } else if (netRow == count(HomeRows)) {
                netManualDisconnect = true;
                netRetryAt = 0;
                netAutoScan = false;
                if (netOn) sendNetwork(WifiCommand::Disconnect);
            } else {
                constexpr NetPage pages[] = {NetPage::Scan, NetPage::Saved, NetPage::Trusted, NetPage::Policy,
                    NetPage::Server, NetPage::NetworkTime, NetPage::Power, NetPage::Diagnostics, NetPage::Security};
                openNetwork(pages[netRow - 1]);
            }
            return;
        }
        case NetPage::Scan: case NetPage::Saved: case NetPage::Trusted: {
            uint8_t entries[WifiCapacity];
            const int used = networkRows(entries);
            const int controls = netPage == NetPage::Scan ? 3 : netPage == NetPage::Saved ? 1 : 0;
            menu(std::max(1, used + controls));
            if (!key.enter) return;
            netProfileTrustedList = netPage == NetPage::Trusted;
            if (netPage == NetPage::Scan && netRow == 0) { netAutoScan = false; sendNetwork(WifiCommand::Scan); return; }
            if (netPage == NetPage::Scan && netRow == 1) { netSort = cycle(netSort, 1, 3); return; }
            netSlot = -1;
            netDraft = {};
            selectedAp = {};
            if (netPage == NetPage::Scan && netRow >= controls && netRow < used + controls) {
                const auto& id = netStatus.scans[entries[netRow - controls]].identity;
                if (id.security == WifiSecurity::Unsupported) { message = networkError(NetError::Security); return; }
                selectedAp = id;
                for (unsigned i = 0; i < WifiCapacity; ++i)
                    if (netSettings.profiles[i] && matchWifi(netSettings.profiles[i].identity, id)) { netSlot = i; break; }
                if (netSlot < 0) { netDraft.identity = id; netDraft.hidden = !id.ssid[0]; }
            } else if (netPage != NetPage::Scan && netRow >= controls && netRow < used + controls) netSlot = entries[netRow - controls];
            else if (netPage == NetPage::Trusted) return;
            else netDraft.hidden = netPage == NetPage::Scan;
            if (netSlot >= 0) netDraft = netSettings.profiles[netSlot];
            openNetwork(NetPage::Profile, netDraft ? 0 : 1);
            return;
        }
        case NetPage::Profile: {
            menu(count(ProfileRows));
            if (!action) return;
            switch (netRow) {
                case 0: if (key.enter) connectNetworkProfile(); break;
                case 1: if (key.enter) editNetworkField(NetField::Ssid); break;
                case 2: if (key.enter) editNetworkField(NetField::Name); break;
                case 3: if (key.x) netDraft.identity.security = WifiSecurity(cycle(int(netDraft.identity.security), key.x, 5)); break;
                case 4: netDraft.hidden = !netDraft.hidden; break;
                case 5:
                    if (hasBssid(netDraft.identity)) memset(netDraft.identity.bssid, 0, 6);
                    else if (matchWifi(netDraft.identity, selectedAp) && selectedAp.ssid[0])
                        memcpy(netDraft.identity.bssid, selectedAp.bssid, 6);
                    else if (netStatus.state == WifiState::Connected && matchWifi(netDraft.identity, netStatus.current))
                        memcpy(netDraft.identity.bssid, netStatus.current.bssid, 6);
                    else message = "Choose an AP from a scan";
                    break;
                case 6: if (key.x) netDraft.priority = stepRange(netDraft.priority, key.x, 0, 9); break;
                case 7: netDraft.autoConnect = !netDraft.autoConnect; break;
                case 8:
                    netDraft.trusted = !netDraft.trusted;
                    if (!netDraft.trusted) netDraft.syncAllowed = false;
                    break;
                case 9: if (netDraft.trusted) netDraft.syncAllowed = !netDraft.syncAllowed; else message = "Mark profile trusted first"; break;
                case 10:
                    if (!draftMatchesProfile()) { message = "Save changed profile first"; return; }
                    if (netDraft.identity.security == WifiSecurity::Open) { message = "Open network has no password"; return; }
                    if (key.enter && netSlot >= 0) { netConnectAfterPassword = false; editNetworkField(NetField::Password); }
                    else message = "Save profile first";
                    break;
                case 11: {
                    if (!key.enter) return;
                    if (!netDraft || netDraft.identity.security == WifiSecurity::Unsupported) { message = "Check SSID and security"; return; }
                    int slot = netSlot;
                    for (int i = 0; slot < 0 && i < int(WifiCapacity); ++i) if (!netSettings.profiles[i]) slot = i;
                    if (slot < 0) { message = "All 20 profiles used"; return; }
                    auto previous = netSettings.profiles[slot];
                    if (!netDraft.name[0]) strcpy(netDraft.name, netDraft.identity.ssid);
                    netSettings.profiles[slot] = netDraft;
                    if (!saveNetwork()) { netSettings.profiles[slot] = previous; return; }
                    if (strcmp(previous.identity.ssid, netDraft.identity.ssid) || previous.identity.security != netDraft.identity.security
                        || memcmp(previous.identity.bssid, netDraft.identity.bssid, 6)) {
                        wipeSecret(netSecrets[slot], WifiSecretSize);
                        netLastConnection[slot] = 0;
                        netLastError[slot] = NetError::None;
                        if (netLastSlot == slot) netLastSlot = -1;
                        if (mmxRestoreSlot == slot) mmxRestoreSlot = -1;
                        if (netStatus.profile == slot || netAttemptSlot == slot) { netManualDisconnect = true; sendNetwork(WifiCommand::Disconnect); }
                    }
                    netSlot = slot;
                    message = "Profile saved";
                    break;
                }
                case 12:
                    if (key.enter && netSlot >= 0) { netConfirm = NetConfirm::Forget; openNetwork(NetPage::Confirm); }
                    break;
            }
            return;
        }
        case NetPage::Policy:
            menu(count(PolicyRows));
            if (!action) return;
            switch (netRow) {
                case 0:
                    if (key.x) {
                        netSettings.policy = NetworkPolicy(cycle(int(netSettings.policy), key.x, 4));
                        if (netSettings.autoConnect && netOn && !netManualDisconnect) netRetryAt = millis() | 1u;
                        if (netSettings.policy == NetworkPolicy::Offline) {
                            sendNetwork(WifiCommand::Off);
                        }
                    } else return;
                    break;
                case 1: netSettings.startup = !netSettings.startup; break;
                case 2:
                    netSettings.autoConnect = !netSettings.autoConnect;
                    if (netSettings.autoConnect && netOn && !netManualDisconnect) netRetryAt = millis() | 1u;
                    else { netRetryAt = 0; netAutoScan = false; }
                    break;
                case 3:
                    netSettings.reconnect = !netSettings.reconnect;
                    if (!netSettings.reconnect && netRetries) { netRetryAt = 0; netAutoScan = false; }
                    break;
                case 4:
                    netSettings.allowOpen = !netSettings.allowOpen;
                    if (!netSettings.allowOpen && ((netStatus.state == WifiState::Connected && netStatus.current.security == WifiSecurity::Open)
                        || netStatus.state == WifiState::Connecting || netStatus.state == WifiState::Authenticating || netStatus.state == WifiState::ObtainingIp)) {
                        netManualDisconnect = true;
                        sendNetwork(WifiCommand::Disconnect);
                    }
                    break;
                case 5: if (key.x) netSettings.timeout = stepRange(netSettings.timeout, key.x, 5, 60); else return; break;
                case 6: if (key.x) netSettings.retryInterval = stepRange(netSettings.retryInterval, key.x, 5, 60); else return; break;
                case 7: if (key.x) netSettings.retryLimit = stepRange(netSettings.retryLimit, key.x, 0, 10); else return; break;
            }
            saveNetwork();
            return;
        case NetPage::Power:
            menu(count(PowerRows));
            if (!action) return;
            switch (netRow) {
                case 0: netSettings.standby = !netSettings.standby; break;
                case 1: netSettings.duringRecording = !netSettings.duringRecording; break;
                case 2: netSettings.powerSaveOff = !netSettings.powerSaveOff; break;
                case 3: netSettings.autoOff = !netSettings.autoOff; break;
                case 4: if (key.x) netSettings.idleSeconds = stepRange(netSettings.idleSeconds, key.x * 15, 15, 3600); else return; break;
                case 5: netSettings.restore = !netSettings.restore; break;
            }
            saveNetwork();
            return;
        case NetPage::Server:
            menu(count(ServerRows));
            if (!action) return;
            if (netRow < 3 && key.enter) editNetworkField(NetField(int(NetField::ServerName) + netRow));
            else if (netRow == 3 && key.x) { netSettings.serverMode = EndpointMode(cycle(int(netSettings.serverMode), key.x, 3)); serverResult = {}; saveNetwork(); }
            else if (netRow == 4) { netSettings.remoteFallback = !netSettings.remoteFallback; saveNetwork(); }
            else if (netRow == 5 && key.x) { netSettings.serverTimeout = stepRange(netSettings.serverTimeout, key.x, 1, 15); saveNetwork(); }
            else if (netRow == 6 && key.enter) {
                if (netJobActive) { cancelNetJob(); netJobDiscard = true; }
                else startNetworkJob(NetJobMode::Probe);
            }
            return;
        case NetPage::NetworkTime:
            menu(count(TimeRows));
            if (!action) return;
            switch (netRow) {
                case 0:
                    if (key.enter) { if (netJobActive) { cancelNetJob(); netJobDiscard = true; } else startNetworkJob(NetJobMode::Clock); }
                    break;
                case 1:
                    if (key.enter && netTimeCandidate) { netConfirm = NetConfirm::Clock; openNetwork(NetPage::Confirm); }
                    break;
                case 2: netSettings.timeAuto = !netSettings.timeAuto; netNextSync = millis(); saveNetwork(); break;
                case 3: netSettings.timeOnConnect = !netSettings.timeOnConnect; saveNetwork(); break;
                case 4: case 5: if (key.enter) editNetworkField(netRow == 4 ? NetField::NtpOne : NetField::NtpTwo); break;
                case 6: if (key.x) { netSettings.timeInterval = stepRange(netSettings.timeInterval, key.x * 5, 5, 1440); saveNetwork(); } break;
                case 7:
                    if (key.enter) {
                        openClock(Screen::Settings, 6);
                    }
                    break;
            }
            return;
        case NetPage::Diagnostics:
            menu(count(DiagnosticRows));
            if (key.enter && netRow == count(DiagnosticRows) - 1) {
                for (unsigned i = 0; i < netStatus.historyCount; ++i) {
                    const auto& t = netStatus.history[i];
                    Serial.printf("MNX_WIFI ms=%lu state=%s error=%s op=%s sdk=%d reason=%d\n",
                        (unsigned long)t.at, wifiStateName(t.state), networkError(t.error), t.operation, t.sdk, t.reason);
                }
                message = "Trace sent to serial";
            }
            return;
        case NetPage::Security:
            menu(count(SecurityRows));
            if (key.enter && netRow == count(SecurityRows) - 1) { netConfirm = NetConfirm::ForgetAll; openNetwork(NetPage::Confirm); }
            return;
        case NetPage::Text: {
            if (netField == NetField::Password && !key.enter) {
                passwordCursor.edit(key, netText, netDraft.identity.security == WifiSecurity::Wpa2 ? 64 : 63, netTextCancel, message);
                return;
            }
            if (key.tab) { netTextCancel = !netTextCancel; return; }
            if (key.enter) {
                if (netTextCancel) { netConnectAfterPassword = false; openNetwork(netTextReturn, netTextRow); return; }
                if (netField == NetField::Password) {
                    const auto security = netSlot >= 0 ? netSettings.profiles[netSlot].identity.security : netDraft.identity.security;
                    if (!validateSecret(security, netText, false)) { message = "Use a valid Wi-Fi password"; return; }
                    if (netConnectAfterPassword && !sendNetwork(WifiCommand::Connect, netSlot, netText, true)) return;
                    if (netSlot >= 0) {
                        wipeSecret(netSecrets[netSlot], WifiSecretSize);
                        strcpy(netSecrets[netSlot], netText);
                    }
                    if (netConnectAfterPassword) openNetwork(NetPage::Home);
                    else { openNetwork(netTextReturn, netTextRow); message = "Password held this session"; }
                    netConnectAfterPassword = false;
                    return;
                }
                if (netField == NetField::Ssid || netField == NetField::Name) {
                    if (!*netText) { message = "Enter a name"; return; }
                    if (netField == NetField::Ssid && netDraft.identity.ssid[0] && strcmp(netDraft.identity.ssid, netText)) {
                        memset(netDraft.identity.bssid, 0, 6);
                        selectedAp = {};
                    }
                    strcpy(netField == NetField::Ssid ? netDraft.identity.ssid : netDraft.name, netText);
                    openNetwork(netTextReturn, netTextRow);
                    return;
                }
                Endpoint endpoint;
                if (*netText && (netField == NetField::Local || netField == NetField::Remote) && !parseEndpoint(netText, endpoint)) {
                    message = "Use https://host[:port]"; return;
                }
                if (*netText && (netField == NetField::NtpOne || netField == NetField::NtpTwo) && !validateHost(netText)) {
                    message = "Enter a DNS name or IPv4"; return;
                }
                char* target = netField == NetField::Local ? netSettings.local : netField == NetField::Remote ? netSettings.remote
                    : netField == NetField::NtpOne ? netSettings.ntp[0] : netField == NetField::NtpTwo ? netSettings.ntp[1] : netSettings.serverName;
                strcpy(target, netText);
                if (!*netSettings.ntp[0] && !*netSettings.ntp[1]) strcpy(netSettings.ntp[0], NetworkSettings::defaultPool());
                openNetwork(netTextReturn, netTextRow);
                saveNetwork();
                return;
            }
            const auto used = strlen(netText);
            const size_t max = netField == NetField::Password ? WifiSecretSize - 1
                : netField == NetField::Ssid || netField == NetField::Name || netField == NetField::ServerName ? WifiNameSize - 1
                : netField == NetField::NtpOne || netField == NetField::NtpTwo ? NetworkHostSize - 1 : sizeof(netText) - 1;
            if (key.erase && used) {
                size_t start = used - 1;
                while (start && (uint8_t(netText[start]) & 0xc0) == 0x80) --start;
                netText[start] = 0;
            } else if (key.text >= 32 && key.text <= 126 && used < max) { netText[used] = key.text; netText[used + 1] = 0; }
            return;
        }
        case NetPage::Confirm:
            if (key.x || key.y) netRow = 1 - netRow;
            if (!key.enter) return;
            if (!netRow) {
                Key back;
                back.back = true;
                handleNetwork(back);
                return;
            }
            if (netConfirm == NetConfirm::Open) {
                netManualDisconnect = false;
                netRetries = 0;
                if (sendNetwork(WifiCommand::Connect, netSlot, "", true)) openNetwork(NetPage::Home);
            } else if (netConfirm == NetConfirm::Clock) {
                DateTime date;
                const auto epoch = netTimeCandidate + (millis() - netCandidateAt) / 1000;
                if (!netTimeCandidate || !fromUtc(epoch, settings.wallTime().offset, date)) { message = "Sample expired"; return; }
                if (settings.setClock(date)) {
                    saveClock(true);
                    time.clockChanged(); netLastSync = epoch; netTimeCandidate = 0;
                    openNetwork(NetPage::NetworkTime);
                }
            } else if (netConfirm == NetConfirm::ForgetAll) {
                std::unique_ptr<NetworkSettings> backup(new(std::nothrow) NetworkSettings(netSettings));
                if (!backup) { message = "Memory unavailable"; return; }
                netSettings = {};
                if (!saveNetwork()) { netSettings = *backup; return; }
                for (auto& secret : netSecrets) wipeSecret(secret, sizeof(secret));
                for (unsigned i = 0; i < WifiCapacity; ++i) { netLastConnection[i] = 0; netLastError[i] = NetError::None; }
                netManualDisconnect = true; netOn = false; netResume = false; netRetryAt = 0;
                netAutoScan = false; netTimeCandidate = 0; netClockOnConnect = false;
                netLastSlot = netAttemptSlot = -1;
                serverResult = {}; timeResult = {};
                sendNetwork(WifiCommand::Off); openNetwork(NetPage::Home);
            } else if (netSlot >= 0) {
                const auto old = netSettings.profiles[netSlot];
                netSettings.profiles[netSlot] = {};
                if (!saveNetwork()) { netSettings.profiles[netSlot] = old; return; }
                wipeSecret(netSecrets[netSlot], WifiSecretSize);
                netLastConnection[netSlot] = 0;
                netLastError[netSlot] = NetError::None;
                if (netLastSlot == netSlot) netLastSlot = -1;
                if (mmxRestoreSlot == netSlot) mmxRestoreSlot = -1;
                if (netStatus.profile == netSlot || netAttemptSlot == netSlot) { netManualDisconnect = true; sendNetwork(WifiCommand::Disconnect); }
                openNetwork(NetPage::Saved);
            }
            return;
    }
}

void App::drawNetwork() {
    if (netPage == NetPage::Text) {
        if (netField == NetField::Password) {
            ui.passwordEditor("WI-FI PASSWORD", netText, netDraft.identity.security == WifiSecurity::Wpa2 ? 64 : 63,
                passwordCursor.position, passwordCursor.visible, netTextCancel, message);
        } else {
            const auto length = strlen(netText);
            ui.editor(TextNames[unsigned(netField)], netText + (length > 35 ? length - 35 : 0),
                "Tab selects Save or Cancel", message, netTextCancel);
        }
        return;
    }
    if (netPage == NetPage::Confirm) {
        if (netConfirm == NetConfirm::Clock) {
            char label[32];
            dateLabel(label, sizeof(label), netTimeCandidate, settings.wallTime().offset);
            ui.confirm("CONFIRM LOCAL TIME", label, "ACCEPT", netRow != 0);
        } else if (netConfirm == NetConfirm::Open) ui.confirm("OPEN NETWORK", "Wi-Fi link is unencrypted", "JOIN", netRow != 0);
        else if (netConfirm == NetConfirm::ForgetAll) ui.confirm("RESET NETWORK", "Clear profiles and preferences", "RESET", netRow != 0);
        else ui.confirm("FORGET NETWORK", netDraft.name, "FORGET", netRow != 0);
        if (message) ui.notice("NETWORK", message, "DEL Back", true);
        return;
    }
    ControlRow rows[count(DiagnosticRows)];
    char labels[ScanCapacity][20];
    const char* heading = "NETWORK";
    const char* footer = "ENTER Select";
    int used = 0;
    const auto set = [&](const char* const* names, int size) {
        used = size;
        for (int i = 0; i < used; ++i) rows[i].label = names[i];
    };
    const bool connected = netStatus.state == WifiState::Connected;
    switch (netPage) {
        case NetPage::Home:
            set(HomeRows, count(HomeRows));
            value(rows[0], wifiStateName(netRetryAt && netRetries ? WifiState::ReconnectWait : netStatus.state));
            if (connected) nameLabel(rows[1].value, 16, netStatus.current.ssid);
            if (netStatus.state == WifiState::Error) value(rows[0], netStatus.started ? "ON / ERROR" : "START ERROR");
            if (netStatus.error == NetError::Shutdown) value(rows[0], "STOP ERROR");
            if (netRequest != netStatus.requestId && netStatus.error != NetError::Shutdown)
                value(rows[0], netOn ? "REQUESTED" : "STOPPING");
            rows[used++].label = "Disconnect or cancel";
            if (netStatus.error != NetError::None) footer = networkError(netStatus.error);
            if (netOn && !mmxActive() && (netRequest != netStatus.requestId || !terminal(netStatus.state)))
                footer = "Working  /  DEL cancels this attempt";
            break;
        case NetPage::Scan: case NetPage::Saved: case NetPage::Trusted: {
            uint8_t entries[WifiCapacity];
            const int size = networkRows(entries);
            if (netPage == NetPage::Scan) {
                heading = "AVAILABLE WI-FI";
                constexpr const char* controls[] = {"Scan Wi-Fi", "Sort results", "Add hidden network"};
                constexpr const char* sorts[] = {"SIGNAL", "NAME", "SAVED FIRST"};
                set(controls, count(controls));
                value(rows[1], sorts[netSort]);
                footer = netStatus.state == WifiState::Scanning ? "Scanning  /  DEL cancels this attempt"
                    : netStatus.error != NetError::None ? networkError(netStatus.error) : "S Saved T Trusted C Link";
                for (int i = 0; i < size; ++i) {
                    const auto& ap = netStatus.scans[entries[i]];
                    bool saved = false, trusted = false;
                    for (const auto& p : netSettings.profiles) if (p && matchWifi(p.identity, ap.identity)) {
                        saved = true;
                        trusted |= p.trusted;
                    }
                    const auto hasLink = connected && !memcmp(netStatus.current.bssid, ap.identity.bssid, 6);
                    nameLabel(labels[i], 12, ap.identity.ssid[0] ? ap.identity.ssid : "<hidden>");
                    const size_t end = strlen(labels[i]);
                    snprintf(labels[i] + end, sizeof(labels[i]) - end, " %02X%02X", ap.identity.bssid[4], ap.identity.bssid[5]);
                    rows[used].label = labels[i];
                    const int bars = ap.rssi >= -55 ? 4 : ap.rssi >= -67 ? 3 : ap.rssi >= -78 ? 2 : 1;
                    snprintf(rows[used++].value, sizeof(rows[0].value), "%.7s %.*s %c%c%c", wifiSecurityName(ap.identity.security), bars, "||||",
                        saved ? 'S' : '-', trusted ? 'T' : '-', hasLink ? 'C' : '-');
                }
            } else {
                heading = netPage == NetPage::Saved ? "SAVED NETWORKS" : "TRUSTED NETWORKS";
                if (netPage == NetPage::Saved) rows[used++].label = "Add profile";
                for (int i = 0; i < size; ++i) {
                    const auto slot = entries[i];
                    const auto& p = netSettings.profiles[slot];
                    nameLabel(labels[i], sizeof(labels[i]) - 1, p.name);
                    rows[used].label = labels[i];
                    snprintf(rows[used++].value, sizeof(rows[0].value), "%.7s P%u %s", wifiSecurityName(p.identity.security), p.priority,
                        connected && netStatus.profile == slot ? "LINK" : p.trusted ? "TRUST" : "");
                }
                if (!used) rows[used++].label = "No trusted profiles";
            }
            break;
        }
        case NetPage::Profile:
            heading = netSlot >= 0 ? "NETWORK PROFILE" : "NEW NETWORK";
            set(ProfileRows, count(ProfileRows));
            nameLabel(rows[1].value, sizeof(rows[1].value) - 1, netDraft.identity.ssid);
            nameLabel(rows[2].value, sizeof(rows[2].value) - 1, netDraft.name); value(rows[3], wifiSecurityName(netDraft.identity.security));
            yes(rows[4], netDraft.hidden); yes(rows[5], hasBssid(netDraft.identity)); numeric(rows[6], netDraft.priority);
            yes(rows[7], netDraft.autoConnect); yes(rows[8], netDraft.trusted); yes(rows[9], netDraft.syncAllowed);
            value(rows[10], netSlot < 0 || !netSecrets[netSlot][0] ? "SESSION EMPTY" : "SESSION ONLY");
            if (netSlot >= 0) {
                dateLabel(rows[13].value, sizeof(rows[13].value), netLastConnection[netSlot]);
                value(rows[14], networkError(netLastError[netSlot]));
            }
            footer = "< > Adjust  ENTER Select";
            break;
        case NetPage::Policy:
            heading = "CONNECTION POLICY";
            set(PolicyRows, count(PolicyRows));
            value(rows[0], PolicyNames[unsigned(netSettings.policy)]);
            yes(rows[1], netSettings.startup); yes(rows[2], netSettings.autoConnect); yes(rows[3], netSettings.reconnect);
            yes(rows[4], netSettings.allowOpen); numeric(rows[5], netSettings.timeout); numeric(rows[6], netSettings.retryInterval);
            numeric(rows[7], netSettings.retryLimit);
            footer = "< > Edit  ENTER Toggle";
            break;
        case NetPage::Power:
            heading = "NETWORK POWER";
            set(PowerRows, count(PowerRows));
            yes(rows[0], netSettings.standby); yes(rows[1], netSettings.duringRecording); yes(rows[2], netSettings.powerSaveOff);
            yes(rows[3], netSettings.autoOff); numeric(rows[4], netSettings.idleSeconds); yes(rows[5], netSettings.restore);
            footer = "< > Edit  ENTER Toggle";
            break;
        case NetPage::Server:
            heading = "SERVER CONNECTION";
            set(ServerRows, count(ServerRows));
            value(rows[0], netSettings.serverName); value(rows[1], *netSettings.local ? netSettings.local : "NOT SET");
            value(rows[2], *netSettings.remote ? netSettings.remote : "NOT SET"); value(rows[3], ModeNames[unsigned(netSettings.serverMode)]);
            yes(rows[4], netSettings.remoteFallback); numeric(rows[5], netSettings.serverTimeout);
            value(rows[6], netJobActive && netJob == NetJobMode::Probe ? "ENTER Cancel" : "ENTER Run");
            value(rows[7], networkAvailability(netSettings, netStatus).associated ? "PASS" : "NO LINK"); ip(rows[8], netStatus.ip);
            if (serverResult.done) value(rows[9], netSettings.serverMode == EndpointMode::Remote || serverResult.candidate
                || (netSettings.serverMode == EndpointMode::Auto && !netSettings.local[0]) ? "REMOTE" : "LOCAL");
            check(rows[10], serverResult.dns); check(rows[11], serverResult.tcp); check(rows[12], serverResult.tls);
            if (serverResult.health) numeric(rows[13], serverResult.health); else check(rows[13], serverResult.https);
            if (serverResult.capabilities) numeric(rows[14], serverResult.capabilities);
            check(rows[15], serverResult.protocol); value(rows[16], serverResult.fingerprint);
            if (serverResult.verifyFlags) snprintf(rows[17].value, sizeof(rows[17].value), "0x%08lx", (unsigned long)serverResult.verifyFlags);
            value(rows[18], "NOT RUN");
            if (serverResult.error != NetError::None) footer = networkError(serverResult.error);
            else if (serverResult.done) footer = "HTTPS response received";
            break;
        case NetPage::NetworkTime:
            heading = "NETWORK TIME";
            set(TimeRows, count(TimeRows));
            value(rows[0], netJobActive && netJob == NetJobMode::Clock ? "ENTER Cancel" : "ENTER Sync");
            dateLabel(rows[1].value, sizeof(rows[1].value), netTimeCandidate, settings.wallTime().offset);
            yes(rows[2], netSettings.timeAuto); yes(rows[3], netSettings.timeOnConnect);
            value(rows[4], netSettings.ntp[0]); value(rows[5], netSettings.ntp[1]); numeric(rows[6], netSettings.timeInterval);
            formatOffset(settings.wallTime().offset, rows[7].value, sizeof(rows[7].value));
            dateLabel(rows[8].value, sizeof(rows[8].value), netLastSync);
            value(rows[9], phone::sourceName(settings.clockSource()));
            value(rows[10], settings.networkClock() ? "NTP / DEVICE CLOCK" : settings.tlsTime() ? "USER CONFIRMED" : "UNCONFIRMED");
            if (timeResult.error != NetError::None) footer = networkError(timeResult.error);
            else if (netTimeCandidate) footer = "ENTER to confirm TLS time";
            break;
        case NetPage::Diagnostics:
            heading = "NETWORK DIAGNOSTICS";
            set(DiagnosticRows, count(DiagnosticRows));
            value(rows[0], wifiStateName(netStatus.state)); nameLabel(rows[1].value, sizeof(rows[1].value) - 1, netStatus.current.ssid);
            ip(rows[2], netStatus.ip); ip(rows[3], netStatus.gateway); ip(rows[4], netStatus.mask);
            ip(rows[5], netStatus.dns[0]); ip(rows[6], netStatus.dns[1]);
            if (netStatus.state != WifiState::Disabled) mac(rows[7], netStatus.mac);
            if (connected) {
                mac(rows[8], netStatus.current.bssid); numeric(rows[9], netStatus.rssi); numeric(rows[10], netStatus.channel);
                value(rows[11], wifiSecurityName(netStatus.current.security)); numeric(rows[12], (millis() - netStatus.startedAt) / 1000);
            }
            numeric(rows[13], netStatus.attempts); value(rows[14], networkError(netStatus.error));
            check(rows[15], serverResult.dns); check(rows[16], serverResult.tls); check(rows[17], serverResult.https);
            value(rows[18], timeResult.error != NetError::None ? networkError(timeResult.error) : netLastSync ? "SYNCED" : "--");
            numeric(rows[19], ESP.getFreeHeap()); numeric(rows[20], ESP.getMaxAllocHeap());
            value(rows[21], netStatus.operation); numeric(rows[22], netStatus.sdk); numeric(rows[23], netStatus.reason);
            value(rows[24], "ENTER");
            footer = "Last results";
            break;
        case NetPage::Security:
            heading = "NETWORK SECURITY";
            set(SecurityRows, count(SecurityRows));
            value(rows[0], "RAM SESSION ONLY"); value(rows[1], "TLS 1.2"); value(rows[2], "local_ca.pem");
            value(rows[3], "remote_ca.pem"); value(rows[4], settings.tlsTime() ? "USER CONFIRMED" : "REQUIRED");
            value(rows[5], "UNAVAILABLE");
            break;
        default: return;
    }
    ui.controls(ControlPage::Network, rows, used, std::min(netRow, used - 1), message ? message : footer, heading);
}

}
