#include "App.h"
#include <cstdio>

namespace mnx {
using namespace phone;

bool App::savePhone(const Preferences& prefs) {
    if (!phoneReady || !save(prefs)) {
        phoneResult = Result::Storage;
        return false;
    }
    phonePrefs = prefs;
    return true;
}

void App::initPhone() {
    phoneReady = load(phonePrefs);
    if (!phoneReady) { phoneResult = Result::Storage; return; }
    bool reboot = false;
    int64_t utc = 0;
    const bool kept = retained(utc,reboot);
    if (kept) settings.setSample(utc,phonePrefs.offset,Source::Internal);
    else if (phonePrefs.last && (!settings.clockKnown() || phonePrefs.last >= settings.wallTime().utc))
        settings.setSample(phonePrefs.last,phonePrefs.offset,Source::Estimate);
    phoneRetry.boot(phonePrefs,reboot,kept,millis());
    measure("boot");
}

void App::cancelPhone() {
    if (phonePending && phoneRadio.work != Work::Remove) phoneRadio.cancel = true;
    phoneReplace = false;
}

void App::saveClock(bool manual) {
    cancelPhone();
    phoneRetry.scheduled = phoneFallback = false;
    const auto wall = settings.wallTime();
    if (!install(wall.utc)) phoneResult = Result::Invalid;
    Preferences p = phonePrefs;
    p.last = wall.utc;
    p.offset = wall.offset;
    p.source = settings.clockSource();
    if (manual) p.fixedZone = 1;
    savePhone(p);
}

void App::beginPhone(Work work, bool automatic) {
    if (!phoneReady) { phoneResult = Result::Storage; return; }
    if (phonePending || session || recovering || usb.active || reacting || mmxActive() ||
        netJobActive || screen == Screen::Radio || screen == Screen::RadioTransition || screen == Screen::Player || battery.status().critical) {
        phoneResult = Result::Busy;
        return;
    }
    if ((work == Work::Sync && !phonePrefs.trusted) || (work == Work::Remove && !phonePrefs.removing)
        || (work == Work::Pair && (phonePrefs.trusted || phonePrefs.removing))) return;
    phoneRetry.scheduled = phoneFallback = false;
    phoneAutomatic = automatic;
    phoneResult = Result::None;
    const auto wall = settings.wallTime();
    phoneRadio.reference = wall.reliable ? wall.utc : 0;
    measure("before");
    phonePending = phoneRadio.start(work,phonePrefs);
    phoneStage = phoneRadio.stage.load();
    if (phonePending) power.acquire(PowerOwner::Bluetooth);
    else {
        phoneResult = Result::Radio;
        if (automatic) phoneRetry.failed(phonePrefs,millis());
    }
    dirty = true;
}

void App::tickPhone(uint32_t now) {
    if (!phoneReady) return;
    const bool blocked = session || reacting || usb.active || mmxActive() || netJobActive ||
        battery.status().critical || screen == Screen::Radio || screen == Screen::RadioTransition || screen == Screen::Player || recovering;
    if (!phonePending) {
        if (blocked || screen == Screen::Clock || phoneAsk || power.dark()) return;
        if (phoneFallback && netOn && networkAvailability(netSettings,netStatus).trusted &&
            netRequest == netStatus.requestId && !netTimeCandidate) {
            phoneFallback = false;
            const auto* old = message;
            startNetworkJob(NetJobMode::Clock);
            message = old;
        } else if (phoneRetry.due(now)) beginPhone(Work::Sync,true);
        return;
    }
    if (blocked || (screen == Screen::Clock && clockChanged)) cancelPhone();
    const auto stage = phoneRadio.stage.load();
    if (phoneStage != stage) {
        phoneStage = stage;
        if (screen == Screen::Phone) dirty = true;
    }
    if (phoneRadio.running) return;
    power.release(PowerOwner::Bluetooth);
    measure("after");
    phonePending = false;
    dirty = true;
    const auto work = phoneRadio.work;
    phoneResult = phoneRadio.outcome;
    if (work == Work::Remove) {
        if (phoneResult == Result::Removed) {
            auto p = phonePrefs;
            p.peer = Peer{};
            p.removing = 0;
            if (savePhone(p) && phoneReplace && screen == Screen::Phone) beginPhone(Work::Pair);
        }
        phoneReplace = false;
        return;
    }
    if (phoneRadio.cancel && phoneResult != Result::Stop) phoneResult = Result::Cancel;
    if (phoneResult == Result::Ok) {
        const auto& sample = phoneRadio.sample;
        const uint32_t age = millis()-sample.at;
        const int64_t utc = sample.utc + age/1000;
        if (age > 5000 || utc > INT32_MAX || !phoneRadio.peer.valid() ||
            (work == Work::Sync && (!phonePrefs.trusted || !phonePrefs.peer.matches(phoneRadio.peer)))) {
            phoneResult = Result::Invalid;
        } else {
            auto p = phonePrefs;
            p.peer = phoneRadio.peer;
            p.trusted = 1;
            if (work == Work::Pair) p.automatic = 1;
            p.source = Source::Phone;
            p.offset = sample.offset;
            p.lastPhone = p.last = utc;
            if (savePhone(p)) {
                if (install(utc) && settings.setSample(utc,p.offset,Source::Phone)) {
                    netTimeCandidate = 0;
                    time.clockChanged();
                    if (screen == Screen::Clock && !clockChanged) clockDraft = settings.dateTime();
                    return;
                }
                phoneResult = Result::Invalid;
            }
        }
    }
    if (work == Work::Pair && phoneRadio.peer.valid() && !phonePrefs.trusted &&
        (phoneRadio.outcome == Result::Ok || phoneResult == Result::Storage)) {
        // The main loop can cancel after the worker has finished. Never
        // authorize that bond. Offer targeted cleanup even if NVS is full.
        auto pending = phonePrefs;
        pending.peer = phoneRadio.peer;
        pending.revoke();
        phonePrefs = pending;
        savePhone(pending);
    }
    if (work == Work::Sync && phoneResult != Result::Stop && (phoneResult != Result::Cancel || blocked)) {
        if (phoneAutomatic) phoneRetry.failed(phonePrefs,now);
        phoneFallback = phonePrefs.ntp && phoneResult != Result::Cancel;
    }
}

namespace {
enum Row { Action, State, Auto, Restart, RetryMode, Timeout, Zone, Fallback, Change, Forget,
           Phone, Last, SourceRow, Validity, Ble, AutoOff, Rows };
constexpr const char* modes[] = {"BOOT ONLY","RETRY ONCE","EVERY 5 MIN","EVERY 15 MIN","EVERY 30 MIN","MANUAL ONLY"};
}
void App::handlePhone(const Key& k) {
    if (phonePending) {
        if (k.back) cancelPhone();
        else if (k.enter && phoneRadio.stage == Stage::Compare && phoneStage == Stage::Compare) phoneRadio.accept = true;
        return;
    }
    if (phoneAsk) {
        if (k.x) phoneYes = !phoneYes;
        if (k.back || k.enter) {
            phoneAsk = false;
            if (k.enter && phoneYes) {
                auto p = phonePrefs;
                p.revoke();
                if (!savePhone(p)) return;
                phoneReplace = phoneRow == Change;
                phoneRow = Action;
                beginPhone(Work::Remove);
            }
        }
        return;
    }
    if (k.back) { openClock(clockReturn); return; }
    if (k.y) { phoneRow = (phoneRow + k.y + Rows) % Rows; return; }
    if (!k.x && !k.enter) return;
    const int step = k.x ? k.x : 1;
    auto p = phonePrefs;
    switch (phoneRow) {
    case Action:
        if (k.enter) beginPhone(p.removing ? Work::Remove : p.trusted ? Work::Sync : Work::Pair);
        return;
    case Auto: p.automatic ^= 1; break;
    case Restart: p.restart ^= 1; break;
    case RetryMode: p.retry = (p.retry+step+6)%6; break;
    case Timeout: p.timeout = (p.timeout+step+4)%4; break;
    case Zone:
        p.fixedZone ^= 1;
        p.offset = settings.dateTime().offset;
        break;
    case Fallback: p.ntp ^= 1; break;
    case Change: case Forget:
        if (p.trusted && k.enter) { phoneAsk = true; phoneYes = false; }
        return;
    default: return;
    }
    if (savePhone(p)) {
        if (!p.automatic || p.retry == 5 || phoneRow == RetryMode) phoneRetry.scheduled = false;
        if (!p.ntp) phoneFallback = false;
    }
}

void App::drawPhone() {
    if (phoneAsk) {
        ui.confirm(phoneRow == Change ? "CHANGE DEVICE?" : "FORGET DEVICE?",
            "Remove bond and turn auto sync off?",phoneRow == Change ? "CHANGE" : "FORGET",phoneYes);
        return;
    }
    if (phonePending) {
        ui.phoneProgress(phase(phoneStage),phoneStage == Stage::Compare ? int(phoneRadio.code.load()) : -1,
            phoneRadio.work == Work::Remove);
        return;
    }
    const auto& p = phonePrefs;
    ControlRow rows[Rows];
    auto row = [&](int i,const char* name,const char* value) {
        rows[i].label = name;
        snprintf(rows[i].value,sizeof(rows[i].value),"%s",value);
    };
    row(Action,p.removing ? "Finish removal" : p.trusted ? "Sync Now" : "Pair New Device","ENTER");
    row(State,"Last result",status(phoneResult));
    row(Auto,"Sync on power-on",p.automatic ? "ON" : "OFF");
    row(Restart,"Sync on restart",p.restart ? "ON" : "OFF");
    row(RetryMode,"Retry policy",modes[p.retry]);
    row(Timeout,"Sync timeout","");
    snprintf(rows[Timeout].value,22,"%u SEC",p.seconds());
    char offset[9];
    formatOffset(settings.dateTime().offset,offset,sizeof(offset));
    row(Zone,"Time zone",p.fixedZone ? offset : "FROM PHONE");
    row(Fallback,"NTP fallback",p.ntp ? "TRUSTED WI-FI" : "OFF");
    row(Change,"Change device",p.trusted ? "ENTER" : "--");
    row(Forget,"Forget device",p.trusted ? "ENTER" : "--");
    row(Phone,"Phone",p.removing ? "REVOKED" : "NOT PAIRED");
    if (p.trusted) snprintf(rows[Phone].value,22,"TRUSTED **%02X%02X",p.peer.id[1],p.peer.id[0]);
    row(Last,"Last CTS","--");
    DateTime d;
    if (p.lastPhone && fromUtc(p.lastPhone,0,d)) snprintf(rows[Last].value,22,"%04d-%02d-%02d %02d:%02dZ",d.year,d.month,d.day,d.hour,d.minute);
    row(SourceRow,"Time source",sourceName(settings.clockSource()));
    row(Validity,"Clock",settings.clockEstimated() ? "ESTIMATED" : settings.clockKnown() ? "SET" : "UNSYNCED");
    row(Ble,"Bluetooth",phase(phoneRadio.stage.load()));
    row(AutoOff,"BLE auto-off","ON");
    ui.controls(ControlPage::Time,rows,Rows,phoneRow,phoneRetry.scheduled ? "Retry pending    DEL Back" :
        phoneRow == Zone ? "Phone / editor offset   DEL Back" : "ENTER Select   DEL Back","TRUSTED DEVICE");
}
}
