#include "App.h"
#include "UsbAudio.h"

namespace mnx {

void App::openConnect(bool setup) {
    usb.fromSettings = setup;
    usb.page = setup ? MmxConnect::Settings : MmxConnect::Home;
    usb.focusSet = false;
    usb.row = 0;
    show(Screen::Connect);
}

void App::handleConnect(const Key& key) {
    using U = MmxConnect;
    const auto page = usb.page;
    message = nullptr;
    if (page == U::CaptureBlocked || page == U::Stop) {
        if (key.enter && page == U::Stop) usb.stop();
        if (key.back || key.enter) usb.page = U::Home;
        return;
    }
    if (page == U::Behavior || page == U::Diagnostics || page == U::Info) {
        if (key.back || key.enter) usb.page = usb.active ? U::Home : U::Settings;
        return;
    }
    const auto change = [&]() {
        settings.fullUsb = !settings.fullUsb;
        if (!persist()) settings.fullUsb = !settings.fullUsb;
    };
    if (page == U::Settings) {
        if (key.back) {
            if (usb.fromSettings) show(Screen::Settings);
            else usb.page = U::Home;
        } else if (key.y) usb.row = (usb.row + key.y + 4) % 4;
        else if (!usb.row && (key.x || key.enter)) change();
        else if (key.enter) usb.page = usb.row == 1 ? U::Behavior : usb.row == 2 ? U::Diagnostics : U::Info;
        return;
    }
    if (key.back) {
        if (usb.active) usb.page = U::Stop;
        else if (page == U::Warning) usb.page = U::Home;
        else show(Screen::Home);
        return;
    }
    if (page == U::Home) {
        if (key.x) { usb.focusSet = !usb.focusSet; return; }
        if (key.y && !usb.active) { change(); return; }
        if (!key.enter) return;
        if (usb.focusSet) { usb.page = usb.active ? U::Diagnostics : U::Settings; return; }
        if (usb.active) { usb.page = U::Stop; return; }
        if (settings.fullUsb) { usb.page = U::Warning; return; }
    }
    if (!key.enter || usb.active) return;
    usb.page = U::Home;
    if (notebook || session || recovering || returningAfterTake || netJobActive || reacting) {
        message = "SD busy / retry";
        return;
    }
    if (!storage.ready()) { message = "No writable SD"; return; }
    if (usbAudio::selected()) { message = "Select speaker in Sound Feedback"; return; }
    if (!usb.available) { message = "USB unavailable"; return; }
    if (battery.status().critical) { message = "Battery critical"; return; }
    stopMmx("Stopped for MMX CONNECT", true);
    if (mmxActive()) { message = "Close MMX first"; return; }
    player.close();
    music.close();
    if (!prepareMusic() && !settings.fullUsb) { message = "Check MMX/MUSIC"; return; }
    if (menuWritePending && settings.menuLayout.remember) settings.menuLayout.last = tile;
    if (menuWritePending || timeConfigDirty || volumeDirty || settings.migrationPending()) {
        if (!persist()) return;
        menuWritePending = timeConfigDirty = volumeDirty = false;
    }
    power.acquire(PowerOwner::Storage);
    if (!usb.start(storage, settings.fullUsb)) {
        power.release(PowerOwner::Storage);
        message = usb.error;
    }
}

void App::tickConnect(uint32_t now) {
    if (usb.tick(storage, now)) {
        power.release(PowerOwner::Storage);
        power.wake(now);
        usb.focusSet = false;
        usb.page = MmxConnect::Home;
        if (storage.ready()) {
            space = storage.space();
            const bool playlist = music.active;
            music.active = false;
            refreshLibrary();
            music.active = playlist;
            music.scan();
        } else {
            space = {};
            library.count = library.total = library.start = 0;
            selected = 0;
        }
        message = usb.error ? usb.error : "Ejected / SD ready";
        dirty = true;
    }
    if (!usb.active && music.scanning() && music.tick()) music.close();
}
}
