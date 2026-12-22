#include "App.h"

#include <algorithm>
#include <cstring>

namespace mnx {
namespace {
constexpr const char* Settings[] = {"Access Point Settings", "Media Server Settings", "Connection Information", "Libraries",
    "Security", "Power Management", "Diagnostics", "Save changes"};
constexpr const char* Access[] = {"SSID", "Wi-Fi password", "Channel", "Maximum clients", "Local IP", "DHCP lease (min)"};
constexpr const char* ServerRows[] = {"Idle timeout (sec)", "Allow downloads"};
constexpr const char* Connection[] = {"SSID", "Local IP", "Show password", "Wi-Fi connection QR", "Player URL QR"};
constexpr const char* Libraries[] = {"Music tracks", "Voice notes", "Share voice notes"};
constexpr const char* Security[] = {"Transport", "Voice access", "Disconnect web clients"};
constexpr const char* Power[] = {"Keep server in standby", "Stop server on exit", "Restore previous Wi-Fi", "Low battery shutdown"};
constexpr const char* Diagnostics[] = {"Last error / status", "Clients / streams", "Free / minimum heap", "Largest heap block", "SD read KiB/s", "HTTP send KiB/s", "Application bytes"};
constexpr const char* States[] = {"STOPPED", "INDEXING SD", "STARTING AP", "SERVER READY", "SD PACKAGE NEEDED", "STOPPING", "SERVER ERROR"};
template <size_t N> constexpr int count(const char* const (&)[N]) { return N; }
void value(ControlRow& row, const char* text) { snprintf(row.value, sizeof(row.value), "%s", text); }
void number(ControlRow& row, unsigned value) { snprintf(row.value, sizeof(row.value), "%u", value); }
void flag(ControlRow& row, bool active) { value(row, active ? "ON" : "OFF"); }

void wifiEscape(const char* text, char*& to) {
    for (; *text; ++text) {
        if (strchr("\\;,:\"", *text)) *to++ = '\\';
        *to++ = *text;
    }
}
}

bool App::mmxActive() const {
    const auto state = mmxServer().status().state;
    return state == MmxState::Indexing || state == MmxState::Starting || state == MmxState::Ready || state == MmxState::Diagnostic;
}

void App::openMmx(MmxPage page) {
    if (mmxPage == MmxPage::Edit && page != MmxPage::Edit) wipeSecret(mmxEntry, sizeof(mmxEntry));
    mmxPage = page;
    mmxRow = 0;
    show(Screen::Mmx);
}

void App::startMmx() {
    if (mmxStopping) { message = "Wait for Wi-Fi shutdown"; return; }
    if (netSettings.policy == NetworkPolicy::Offline) { message = "Change OFFLINE network policy"; return; }
    if (session || recovering || battery.status().critical || (settings.mmx.lowBattery && rgbLowBattery())) {
        message = "Wait for SD / recording or charge";
        return;
    }
    if (!mmxServer().prepare(settings.mmx, storage, "", millis())) {
        message = mmxServer().status().error;
        return;
    }
    mmxWasOn = netOn;
    mmxRestoreSlot = networkAvailability(netSettings, netStatus).dhcp ? netStatus.profile : -1;
    mmxRestore = false;
    netRetryAt = 0;
    netAutoScan = false;
    cancelNetworkServices();
    netResume = false;
    netOn = true;
    mmxRequested = false;
    mmxSince = millis();
    openMmx();
}

void App::stopMmx(const char* reason, bool forbidRestore) {
    if (forbidRestore) mmxRestore = false;
    if (!mmxActive() && !mmxRequested) return;
    mmxRestore = !forbidRestore && mmxWasOn && mmxServer().options().restoreWifi;
    netOn = false;
    mmxServer().close(reason);
    // Indexing may still own the previous station, even before AP submission.
    radioConstraints(true, session);
    RadioRequest request;
    request.id = netRequest + 1;
    request.command = WifiCommand::Off;
    mmxStopping = submitRadio(request);
    if (mmxStopping) netRequest = request.id;
    else mmxRestore = false;
    mmxRequested = false;
    if (screen == Screen::Mmx) {
        if (mmxPage == MmxPage::WifiQr || mmxPage == MmxPage::UrlQr || mmxPage == MmxPage::Password || mmxPage == MmxPage::Permission) openMmx();
        message = reason;
        dirty = true;
    }
}

bool App::mmxTick(uint32_t now) {
    auto& mmx = mmxServer();
    if (!mmxActive() && !mmxStopping && !mmxRestore) return false;
    const auto state = mmx.status().state;
    const bool standby = power.state() == PowerState::Standby;
    if (mmxActive()) {
        const auto& config = mmx.options();
        if (session || recovering || netSettings.policy == NetworkPolicy::Offline || battery.status().critical
            || (config.lowBattery && rgbLowBattery()) || (standby && !config.standby) || mmx.expired(now)) {
            const char* reason = session ? "Stopped for recording" : recovering ? "Stopped for SD recovery"
                : rgbLowBattery() ? "Stopped for low battery" : standby ? "Stopped in standby" : "Media server stopped";
            stopMmx(reason, battery.status().critical || netSettings.policy == NetworkPolicy::Offline);
        } else {
            if (readRadio(netStatus, netRequest) && (screen == Screen::Mmx || screen == Screen::Network || dashboardVisible())) dirty = true;
            if (state == MmxState::Indexing || state == MmxState::Starting) {
                if (int32_t(now - mmxSince) > 20000) {
                    stopMmx("MMX startup timed out");
                } else if (state == MmxState::Starting && !mmxRequested) {
                    RadioRequest request;
                    request.command = WifiCommand::StartAccessPoint;
                    strcpy(request.target.ssid, config.ssid);
                    strcpy(request.secret, mmx.password());
                    request.ap.ip = config.ip;
                    request.ap.channel = config.channel;
                    request.ap.clients = config.clients;
                    request.ap.leaseMinutes = config.leaseMinutes;
                    radioConstraints(false, false);
                    request.id = netRequest + 1;
                    if (!(mmxRequested = submitRadio(request))) stopMmx("Unable to start MMX radio");
                    else netRequest = request.id;
                    wipeSecret(request.secret, sizeof(request.secret));
                } else if (mmxRequested && netStatus.requestId == netRequest) {
                    if (netStatus.state == WifiState::Error) stopMmx("AP or DHCP failed");
                    else if (netStatus.state == WifiState::AccessPoint) {
                        char secret[64] = {};
                        const bool firstKey = !mmx.password()[0];
                        const bool received = readAccessPointSecret(secret);
                        const bool stored = !firstKey || (received && mmx.savePassword(secret));
                        if (received && stored) mmx.setPassword(secret);
                        wipeSecret(secret, sizeof(secret));
                        if (!stored) stopMmx("Could not save AP key");
                        else if (!mmx.listen(now)) stopMmx("HTTP or DNS bind failed");
                    }
                }
            } else if (netStatus.state != WifiState::AccessPoint) {
                stopMmx("Access point stopped");
            }
            if (mmxActive()) mmx.tick(now);
        }
        if (screen == Screen::Mmx && (state != mmx.status().state || now - mmxRefresh >= 500)) {
            if (mmxPage != MmxPage::WifiQr && mmxPage != MmxPage::UrlQr && mmxPage != MmxPage::Edit && mmxPage != MmxPage::Password) dirty = true;
            mmxRefresh = now;
        }
        return true;
    }
    if (mmxStopping) {
        if (!readRadio(netStatus, netRequest)) return true;
        if (screen == Screen::Network || screen == Screen::Mmx || dashboardVisible()) dirty = true;
        if (netStatus.state != WifiState::Disabled || netStatus.requestId != netRequest) return true;
        mmxStopping = false;
        if (screen == Screen::Mmx) dirty = true;
    }
    if (mmxRestore) {
        if (session || recovering || standby) return false;
        mmxRestore = false;
        restoreNetwork(mmxRestoreSlot);
    }
    return false;
}

void App::handleMmx(const Key& key) {
    auto& service = mmxServer();
    const auto select = key.enter || key.x;
    const int direction = key.x < 0 ? -1 : 1;
    const auto next = [&](int size) { if (key.y) mmxRow = (mmxRow + key.y + size) % size; };
    const auto beginEdit = [&](MmxField field) {
        openMmx(MmxPage::Edit);
        mmxField = field;
        passwordCursor = {};
        mmxCancel = false;
        if (field == MmxField::Ssid) strcpy(mmxEntry, mmxDraft.ssid);
        else if (field == MmxField::Ip) mmxIpText(mmxDraft.ip, mmxEntry, sizeof(mmxEntry));
        else mmxEntry[0] = 0;
    };
    if (key.back) {
        switch (mmxPage) {
            case MmxPage::Home:
                if (service.options().stopOnExit || service.status().state == MmxState::Indexing
                    || service.status().state == MmxState::Starting) stopMmx();
                show(Screen::Home);
                return;
            case MmxPage::Settings: case MmxPage::Permission: openMmx(); return;
            case MmxPage::Edit: openMmx(MmxPage::Access); return;
            case MmxPage::WifiQr: case MmxPage::UrlQr: case MmxPage::Password: openMmx(MmxPage::Connection); return;
            default: openMmx(MmxPage::Settings); return;
        }
    }
    const bool running = mmxActive();
    switch (mmxPage) {
        case MmxPage::Home:
            if (key.x || key.y) mmxRow = 1 - mmxRow;
            if (!key.enter) return;
            if (mmxRow) { mmxDraft = settings.mmx; openMmx(MmxPage::Settings); }
            else if (running) stopMmx();
            else if (mmxStopping) message = "Wait for Wi-Fi shutdown";
            else if (!netOn) openMmx(MmxPage::Permission);
            else startMmx();
            return;
        case MmxPage::Permission:
            if (key.x || key.y) mmxRow = 1 - mmxRow;
            if (key.enter) { if (mmxRow) startMmx(); else openMmx(); }
            return;
        case MmxPage::Settings: {
            next(count(Settings));
            if (!key.enter) return;
            constexpr MmxPage pages[] = {MmxPage::Access, MmxPage::Server, MmxPage::Connection, MmxPage::Libraries,
                MmxPage::Security, MmxPage::Power, MmxPage::Diagnostics};
            if (mmxRow < count(Settings) - 1) {
#ifndef MNX_HOST
                if (pages[mmxRow] == MmxPage::Diagnostics && !mmxImageBytes) mmxImageBytes = ESP.getSketchSize();
#endif
                openMmx(pages[mmxRow]);
            }
            else {
                if (running || mmxStopping) { message = "Stop server before applying"; return; }
                const auto prior = settings.mmx;
                settings.mmx = mmxDraft;
                if (persist()) message = "MMX settings saved";
                else settings.mmx = prior;
            }
            return;
        }
        case MmxPage::Access:
            next(count(Access));
            if (!select) return;
            if (mmxRow == 0 && key.enter) beginEdit(MmxField::Ssid);
            if (mmxRow == 1 && key.enter) {
                if (running || mmxStopping) message = "Stop MMX to change key";
                else beginEdit(MmxField::Password);
            }
            if (mmxRow == 4 && key.enter) beginEdit(MmxField::Ip);
            if (mmxRow == 2) mmxDraft.channel = constrain(int(mmxDraft.channel) + direction, 1, 11);
            if (mmxRow == 3) mmxDraft.clients = constrain(int(mmxDraft.clients) + direction, 1, 4);
            if (mmxRow == 5) mmxDraft.leaseMinutes = constrain(int(mmxDraft.leaseMinutes) + 5 * direction, 5, 120);
            return;
        case MmxPage::Server:
            next(count(ServerRows));
            if (!select) return;
            if (!mmxRow) mmxDraft.idleSeconds = constrain(int(mmxDraft.idleSeconds) + direction * 30, 30, 3600);
            else mmxDraft.downloads = !mmxDraft.downloads;
            return;
        case MmxPage::Connection:
            next(count(Connection));
            if (!key.enter || !running || !service.password()[0]) return;
            if (mmxRow == 3) openMmx(MmxPage::WifiQr);
            else if (mmxRow == 4) openMmx(MmxPage::UrlQr);
            else if (mmxRow == 2) openMmx(MmxPage::Password);
            return;
        case MmxPage::Libraries:
            next(count(Libraries));
            if (select && mmxRow == 2) mmxDraft.memories = !mmxDraft.memories;
            return;
        case MmxPage::Security:
            next(count(Security));
            if (key.enter && mmxRow == 2 && running) { service.disconnectClients(); message = "Web connections closed"; }
            return;
        case MmxPage::Power:
            next(count(Power));
            if (!select) return;
            if (mmxRow == 0) mmxDraft.standby = !mmxDraft.standby;
            else if (mmxRow == 1) mmxDraft.stopOnExit = !mmxDraft.stopOnExit;
            else if (mmxRow == 2) mmxDraft.restoreWifi = !mmxDraft.restoreWifi;
            else mmxDraft.lowBattery = !mmxDraft.lowBattery;
            return;
        case MmxPage::Diagnostics: next(count(Diagnostics)); return;
        case MmxPage::Edit: {
            const auto length = strlen(mmxEntry);
            if (mmxField == MmxField::Password && !key.enter) {
                passwordCursor.edit(key, mmxEntry, sizeof(mmxEntry) - 1, mmxCancel, message);
                return;
            }
            if (key.tab) mmxCancel = !mmxCancel;
            else if (key.enter) {
                if (!mmxCancel) {
                    if (mmxField == MmxField::Ssid) {
                        if (!mmxSsid(mmxEntry)) { message = "Enter 1-32 characters"; return; }
                        strcpy(mmxDraft.ssid, mmxEntry);
                    } else if (mmxField == MmxField::Password) {
                        if (!mmxPassword(mmxEntry)) { message = "Use 12-63 non-space characters"; return; }
                        if (!service.savePassword(mmxEntry)) { message = "AP key was not saved"; return; }
                    } else if (!mmxLocalAddress(mmxEntry, mmxDraft.ip)) { message = "Private IPv4 ending in .1"; return; }
                }
                openMmx(MmxPage::Access);
            } else if (key.erase && length) mmxEntry[length - 1] = 0;
            else if (key.text >= 32 && key.text <= 126 && length < sizeof(mmxEntry) - 1) {
                mmxEntry[length] = key.text;
                mmxEntry[length + 1] = 0;
            }
            return;
        }
        default: return;
    }
}

void App::drawMmx() {
    if (!dirty) return;
    const auto& service = mmxServer();
    auto stats = service.status();
    const bool running = mmxActive();
    if (netStatus.state == WifiState::AccessPoint && running) stats.clients = netStatus.count;
    const char* status = States[unsigned(mmxStopping ? MmxState::Stopping : stats.state)];
    char ip[16];
    mmxIpText(running ? service.options().ip : settings.mmx.ip, ip, sizeof(ip));
    if (mmxPage == MmxPage::Home) {
        ui.mmxHome(status, running ? service.options().ssid : settings.mmx.ssid, running ? service.options().ip : 0,
            stats, mmxRow, running, storage.cardMounted(), message ? message : stats.error);
        return;
    }
    if (mmxPage == MmxPage::Permission) {
        ui.confirm("ENABLE MMX WI-FI?", "Start local private access point", "START", mmxRow != 0);
        return;
    }
    if (mmxPage == MmxPage::Edit) {
        if (mmxField == MmxField::Password)
            ui.passwordEditor("SAVE WI-FI PASSWORD", mmxEntry, 63, passwordCursor.position, passwordCursor.visible,
                mmxCancel, message ? message : "ENTER saves new AP key");
        else ui.editor(mmxField == MmxField::Ssid ? "MMX SSID" : "MMX ACCESS POINT IP",
            mmxEntry, "Enter to apply", message, mmxCancel);
        return;
    }
    if (mmxPage == MmxPage::Password) { ui.mmxPassword(service.password()); return; }
    if (mmxPage == MmxPage::WifiQr || mmxPage == MmxPage::UrlQr) {
        char qr[224];
        if (mmxPage == MmxPage::UrlQr) snprintf(qr, sizeof(qr), "http://%s/mmx/", ip);
        else {
            strcpy(qr, "WIFI:T:WPA;S:");
            auto* p = qr + strlen(qr);
            wifiEscape(service.options().ssid, p);
            memcpy(p, ";P:", 3);
            p += 3;
            wifiEscape(service.password(), p);
            strcpy(p, ";;");
        }
        ui.mmxQr(qr, mmxPage == MmxPage::UrlQr ? "SCAN PLAYER URL" : "SCAN TO JOIN WI-FI");
        wipeSecret(qr, sizeof(qr));
        return;
    }
    ControlRow rows[count(Settings)]{};
    const char* heading = "MMX SETTINGS";
    const char* const* labels = Settings;
    int total = count(Settings);
    switch (mmxPage) {
        case MmxPage::Access:
            heading = "ACCESS POINT"; labels = Access; total = count(Access);
            value(rows[0], mmxDraft.ssid); value(rows[1], "CHANGE");
            number(rows[2], mmxDraft.channel); number(rows[3], mmxDraft.clients);
            mmxIpText(mmxDraft.ip, rows[4].value, sizeof(rows[4].value));
            number(rows[5], mmxDraft.leaseMinutes);
            break;
        case MmxPage::Server:
            heading = "MEDIA SERVER"; labels = ServerRows; total = count(ServerRows);
            number(rows[0], mmxDraft.idleSeconds); flag(rows[1], mmxDraft.downloads);
            break;
        case MmxPage::Connection:
            heading = "CONNECTION"; labels = Connection; total = count(Connection);
            value(rows[0], running ? service.options().ssid : "STOPPED"); value(rows[1], running ? ip : "--");
            value(rows[2], "HIDDEN");
            value(rows[3], "SCAN"); value(rows[4], "SCAN");
            break;
        case MmxPage::Libraries:
            heading = "MEDIA LIBRARIES"; labels = Libraries; total = count(Libraries);
            number(rows[0], stats.music); number(rows[1], stats.memories); flag(rows[2], mmxDraft.memories);
            break;
        case MmxPage::Security:
            heading = "MEDIA SECURITY"; labels = Security; total = count(Security);
            value(rows[0], "WPA2 / LOCAL HTTP"); value(rows[1], settings.mmx.memories ? "AP CLIENTS" : "OFF"); value(rows[2], "ENTER");
            break;
        case MmxPage::Power:
            heading = "SERVER POWER"; labels = Power; total = count(Power);
            flag(rows[0], mmxDraft.standby); flag(rows[1], mmxDraft.stopOnExit);
            flag(rows[2], mmxDraft.restoreWifi); flag(rows[3], mmxDraft.lowBattery);
            break;
        case MmxPage::Diagnostics:
            heading = "MMX DIAGNOSTICS"; labels = Diagnostics; total = count(Diagnostics);
            value(rows[0], stats.error ? stats.error : stats.limited ? "INDEX LIMIT" : status);
            snprintf(rows[1].value, sizeof(rows[1].value), "%u / %u", stats.clients, stats.streams);
#ifndef MNX_HOST
            snprintf(rows[2].value, sizeof(rows[2].value), "%u / %u", unsigned(ESP.getFreeHeap()), unsigned(ESP.getMinFreeHeap()));
            number(rows[3], ESP.getMaxAllocHeap());
#endif
            number(rows[4], stats.sdKib); number(rows[5], stats.httpKib);
            number(rows[6], mmxImageBytes);
            break;
        default: break;
    }
    for (int i = 0; i < total; ++i) rows[i].label = labels[i];
    ui.controls(ControlPage::Device, rows, total, mmxRow, message ? message : "ENTER Select", heading);
}
}
