#include "App.h"
#include "FutureIntegration.h"
#include "MainMenu.h"
#include "UsbAudio.h"

#include <algorithm>
#include <cctype>

namespace mnx {
namespace {
constexpr const char* EditTitles[] = {"RENAME NOTE", "CATEGORY", "DEVICE NAME", "CUSTOM TIME", "CUSTOM MILLISECONDS", "CUSTOM RGB"};
}

void App::begin() {
    if (!usbAudio::selected()) { usb.begin(); Serial.begin(115200); }
    beginSettingsDiagnostics();
    if (!beginHardware()) bootError = "Cardputer display check failed";
    uiAvailable = ui.begin();
    if (!uiAvailable) {
        Serial.println("MNX_DIAG LCD_FRAME_ALLOCATION_FAILED");
        auto& display = M5Cardputer.Display;
        display.fillScreen(TFT_BLACK);
        display.setTextColor(TFT_WHITE);
        display.drawString("Display memory unavailable", 8, 24);
        return;
    }
    capabilities = hardwareCapabilities();
    usbAudio::boot();
    storage.begin();
    if (storage.directoriesReady()) loadSettings();
    space = storage.space();
    apply();
    batteryHardware = batteryCapabilities();
    started = millis();
    power.begin(started);
    power.acquire(PowerOwner::Boot);
    initPhone();
    startNetwork();
    if (settings.animation) M5Cardputer.Display.setBrightness(0);
    if (settings.startupSound) sound.play(Cue::Startup);
    if (storage.ready()) startRecovery();
    Serial.printf("%s %s | %s | SD=%s\n", Product, Version, boardName(), storage.ready() ? "OK" : "missing");
}

void App::loadSettings() {
    const auto previous = settings.clockCheckpoint();
    const bool reliable = settings.wallTime().reliable;
    settings.load();
    if (reliable) {
        const auto display = settings.clockDisplay;
        settings.restoreClock(previous);
        settings.clockDisplay = display;
    }
    menuWritePending = false;
    if (storage.ready() && settings.migrationPending() && !settings.save())
        Serial.println("Config migration deferred: could not preserve and replace settings");
}

void App::apply() {
    M5Cardputer.Display.setBrightness(settings.brightness);
    lastBrightness = settings.brightness;
    power.backlightSet(lastBrightness, millis());
    M5Cardputer.Speaker.setVolume(settings.volume);
}

bool App::persist() {
    PowerManager::Lease lease(power, PowerOwner::Storage);
    const bool log = settingsScreen(screen);
    if (log) settingsTrace(SettingsEvent::SaveBegin);
    message = nullptr;
    const bool available = !recovering && storage.ready();
    const bool saved = available && settings.save();
    if (saved || !available) traceConfig(saved ? ConfigOperation::Done : ConfigOperation::Failed);
    if (!saved) message = recovering ? "Wait for SD recovery" : "Settings not saved to SD";
    if (log) settingsTrace(saved ? SettingsEvent::SaveEnd : SettingsEvent::SaveFailed);
    return saved;
}

bool App::settingsScreen(Screen value) const {
    return value == Screen::Settings || value == Screen::Phone || value == Screen::MenuPreview || value == Screen::Controls || value == Screen::Clock
        || value == Screen::Brightness || value == Screen::Storage || value == Screen::Assign
        || value == Screen::DashboardSettings || value == Screen::DashboardPreview || value == Screen::Rgb
        || (value == Screen::Time && (timeOrigin == Screen::Settings || timeEditing()))
        || (value == Screen::Edit && editing != Edit::Title && editing != Edit::Category)
        || (value == Screen::Confirm && confirmation != Confirm::Delete)
        || (value == Screen::About && aboutFromSettings);
}

void App::settingsTrace(SettingsEvent event, uint8_t action) {
    const int item = screen == Screen::Settings ? setting : screen == Screen::Clock ? clockField
        : screen == Screen::Storage ? storageIndex : screen == Screen::DashboardSettings ? dashboardRow
        : screen == Screen::Rgb ? rgbRow : screen == Screen::Time ? timeRow : controlIndex;
    traceSettings(event, unsigned(screen), screen == Screen::Time ? int(timePage) : int(control), item, action);
}

void App::show(Screen next) {
    usbSwitchArmed = false;
    if (screen==Screen::Metronome && next!=screen) { stopBeat(); led.cancelRealtime(); }
    if (screen != next) scroll.direction = 0;
    if (screen==Screen::Radio && next!=screen) {
        stopRadio();
        if (next!=Screen::Recording && radioApp->selectionDirty && storage.ready()) saveRadio();
        if (next!=Screen::Recording && radioApp->volumeDirty) {
            if (storage.ready()) persist();
            radioApp->volumeDirty=false;
        }
    }
    if (screen == Screen::Phone && next != screen) phoneAsk = false;
    if (screen == Screen::Connect && next != Screen::Connect && music.scanning()) music.close();
    if (reacting && next != Screen::Reactor) stopReactor();
    menuMotion.cancel();
    if (screen == Screen::Mmx && next != Screen::Mmx && mmxPage == MmxPage::Edit)
        wipeSecret(mmxEntry, sizeof(mmxEntry));
    if (screen == Screen::Network && next != Screen::Network && netPage == NetPage::Text)
        wipeSecret(netText, sizeof(netText));
    const bool wasSettings = settingsScreen(screen);
    if ((screen == Screen::Library || screen == Screen::Player) &&
        next != Screen::Library && next != Screen::Player) music.close();
    if (next == Screen::Library && screen != Screen::Library) refreshLibrary();
    screen = next;
    if (screen == Screen::Dashboard || screen == Screen::DashboardPreview) dashboardEntered = millis();
    if (wasSettings && !settingsScreen(next)) settingsTrace(SettingsEvent::ScreenExit);
    if (next == Screen::Settings && !wasSettings) settingsTrace(SettingsEvent::SettingsOpen);
    else if (settingsScreen(next) && next != Screen::Settings) settingsTrace(SettingsEvent::EditorOpen);
    if (next == Screen::Confirm) confirmSelected = false;
    dirty = true;
    message = nullptr;
}

void App::notice(const char* title, const char* detail, Screen back) {
    returnScreen = back;
    errorTitle = title;
    errorDetail = detail;
    show(Screen::Error);
    playCue(Cue::Error);
}

void App::playCue(Cue cue) {
    if (!beatRun && !reacting && settings.uiSound && screen != Screen::Player && screen != Screen::Recording) {
        sound.play(cue);
    }
}

void App::startRecovery(bool full) {
    stopMmx("Stopped for SD recovery", true);
    if (recovering || !storage.ready()) return;
    recoverySeen = false;
    fullRecovery = full;
    recovering = true;
    power.acquire(PowerOwner::Recovery);
    if (xTaskCreatePinnedToCore([](void* context) {
        auto& self = *static_cast<App*>(context);
        self.recoveryCount = self.storage.recover(self.fullRecovery);
        self.recovering = false;
        vTaskDelete(nullptr);
    }, "mnx_recovery", 12288, this, 1, nullptr, 0) != pdPASS) {
        recovering = false;
        power.release(PowerOwner::Recovery);
        recoverySeen = true;
        strcpy(storageResult, "Could not start recovery");
    }
}

void App::openStorage() {
    stopMmx("Stopped for SD diagnostics", true);
    storageIndex = 0;
    show(Screen::Storage);
}

void App::storageNotice(Screen back) {
    const auto issue = storage.lastIssue();
    snprintf(storageError, sizeof(storageError), "SD-%03u %s", unsigned(issue), sdMessage(issue));
    notice(storageError, sdAction(issue), back);
}

void App::beginRecording(CaptureMode mode) {
    const bool interruptedBeat = beatRun;
    stopBeat();
    cancelPhone();
    if (usb.active) { usb.page = MmxConnect::CaptureBlocked; dirty = true; return; }
    if (music.scanning()) music.close();
    if (session) return;
    const auto now = millis();
    const auto wake = power.wakeSource();
    const bool resume = reacting && reactorDraft[reactor::Resume];
    if (reacting) stopReactor();
    if (screen==Screen::Notes && notebook->browser.dir) {
        notebook->browser.close(); notebook->rescan=true;
    }
    captureReturn = screen == Screen::Player ? Screen::Library : screen == Screen::RadioTransition ? Screen::Home : screen;
    returnPower = power.state();
    priorBrightness = screen == Screen::Dashboard ? power.brightness(settings.dashboard.brightness)
        : power.brightness(settings.brightness, settings.display.standbyBrightness);
    const auto closePlayback = [&]() {
        if (screen != Screen::Player) return;
        player.close();
        power.release(PowerOwner::Playback);
        if (volumeDirty) { persist(); volumeDirty = false; }
    };
    auto reject = [&](const char* title, const char* detail) {
        power.wake(now);
        closePlayback();
        notice(title, detail, captureReturn);
    };
    if (!storage.ready()) {
        power.wake(now);
        closePlayback();
        storageNotice(captureReturn);
        return;
    }
    if (recovering) {
        reject("RECOVERY ACTIVE", "Retry after the SD scan");
        return;
    }
    if (settings.power.lowBattery && battery.status().critical) {
        reject("LOW BATTERY", "Charge before recording");
        return;
    }
    if (!setIdleCpu(false)) {
        reject("RECORD ERROR", "CPU did not return to full speed");
        return;
    }
    stopMmx("Stopped for recording");
    const bool interruptedSound = interruptedBeat || screen == Screen::Player || radioPlayer || sound.active();
    if (screen==Screen::Radio) stopRadio();
    time.deferAlert();
    clearTimeAlert();
    stopAmbient();
    rgbPreview.stop();
    led.cancelDecoration();
    led.cancelAnimation(RgbOwner::RecordEvent);
    led.cancelAnimation(RgbOwner::Stopwatch);
    led.cancelSignal(RgbOwner::Stopwatch);
    closePlayback();
    usbAudio::stop();
    sound.cancel();
    if (interruptedSound) M5Cardputer.Speaker.end();
    quietAfter = millis() + (interruptedSound ? 25 : 0);
    captureDisplaySince = activationMs = now;
    saveFrameCleared = false;
    power.acquire(PowerOwner::Capture);
    power.wake(now);
    quick.begin(mode);
    reactorResume = resume;
    session = true;
    radioConstraints(!netOn || !netSettings.duringRecording || netSettings.policy == NetworkPolicy::Offline, true);
    if (netJobActive) cancelNetJob();
    micStarted = false;
    returningAfterTake = false;
    captureInfo = {};
    captureInfo.mode = mode;
    const auto trigger = settings.capture.binding(mode);
    if (trigger.id == BtnG0) {
        strcpy(captureInfo.trigger, "BTN_G0");
        g0StartMs = g0.pressedAt;
    } else if (mode != CaptureMode::Manual) {
        hotkeyName(trigger, captureInfo.trigger, sizeof(captureInfo.trigger));
    }
    g0TimingPending = trigger.id == BtnG0;
    captureInfo.power = returnPower == PowerState::Standby ? PowerProfile::PowerSave : settings.power.profile;
    captureInfo.wake = wake;
    captureInfo.limit = settings.capture.limit(mode);
    const bool ledEnabled = capabilities.rgbPin >= 0 && (mode == CaptureMode::Manual || settings.capture.led);
    captureInfo.led = ledEnabled && visibleEvent(settings.led.active);
    if (ledEnabled) emitRgb(RgbEvent::RecordPrepare, now, &settings.led.start);
    recordingQuality = settings.capture.quality(mode);
    show(Screen::Recording);
    lastRecord = RecordState::Idle;
    lastDropped = 0;
    preparing = true;
}

void App::returnFromCapture() {
    const auto now = millis();
    sound.cancel();
    M5Cardputer.Speaker.end();
    session = preparing = returningAfterTake = false;
    led.cancelAnimation(RgbOwner::RecordEvent);
    power.release(PowerOwner::Capture);
    power.release(PowerOwner::Feedback);
    const bool standby = settings.power.returnToStandby
        || (captureInfo.mode != CaptureMode::Manual && settings.capture.returnToStandby);
    show(captureReturn!=Screen::Notes && captureReturn!=Screen::Radio
        && settings.dashboard.afterRecording && lastRecord == RecordState::Saved ? Screen::Dashboard : captureReturn);
    power.restore(standby ? PowerState::Standby : returnPower, now);
    quick.advance(power.state() == PowerState::Standby ? CapturePhase::ReturnToStandby : CapturePhase::Idle);
    led.state(power.state() == PowerState::Standby ? LedState::Standby : LedState::Idle, now);
    if (reactorResume && screen == Screen::Reactor && !power.dark() && lastRecord == RecordState::Saved)
        startReactor();
    reactorResume = false;
}

void App::stopRecording(StopReason reason) {
    if (!session) return;
    if (preparing) {
        returnFromCapture();
        return;
    }
    quick.advance(CapturePhase::StopRequested);
    recorder.stop(reason);
}

void App::runRecording() {
    if (!session) return;
    const auto now = millis();
    if (returningAfterTake && int32_t(now - returnAt) >= 0 && !sound.active()
        && !led.showing(currentLed, now)) {
        returnFromCapture();
        return;
    }
    // A release may arrive on the final cue frame. Let the debounce window
    // finish before handing a held capture to the asynchronous SD writer.
    if (preparing && captureInfo.mode == CaptureMode::Hold
        && settings.capture.g0Mode == G0Mode::Hold && !g0.down) return;
    if (preparing && quick.state() == CapturePhase::Waking) {
        quick.advance(CapturePhase::Prepare);
        if (settings.recordingSound.start)
            sound.feedback(settings.recordingSound.startProfile, FeedbackCue::Start, settings.recordingSound.volume);
        return; // Give the preparation indicator a frame before enabling the microphone.
    }
    if (preparing && !sound.active() && int32_t(now - quietAfter) >= 0) {
        preparing = false;
        M5Cardputer.Speaker.end();
        if (!recorder.start(settings.stamp(), sampleRate(recordingQuality), captureInfo)) {
            returnFromCapture();
            power.wake(now);
            if (storage.ready()) notice("AUDIO INIT ERROR", "Cannot start recorder", captureReturn);
            else storageNotice(captureReturn);
            return;
        }
        dirty = true;
    }
    if (preparing) return;
    const auto status = recorder.state();
    if (g0TimingPending) {
        const auto view = recorder.view();
        if (view.hasFirstBlock) {
            g0TimingPending = false;
            g0FirstBlockMs = view.firstBlockMs - g0StartMs;
            Serial.printf("BTN_G0 input_to_mic_ms=%lu input_to_pcm_block_ms=%lu\n",
                (unsigned long)(view.startedMs - g0StartMs), (unsigned long)g0FirstBlockMs);
        }
    }
    if (status == lastRecord) return;
    lastRecord = status;
    dirty = true;
    if (status == RecordState::Recording) {
        led.cancelAnimation(RgbOwner::RecordEvent);
        quick.active();
        if (!micStarted) {
            micStarted = true;
            const auto view = recorder.view();
            const auto nominalCue = settings.recordingSound.start && settings.recordingSound.volume
                ? feedbackDuration(settings.recordingSound.startProfile, FeedbackCue::Start) : 0;
            Serial.printf("RECORD start mode=%s rate=%lu activation_to_capture_ms=%lu start_cue_ms=%u heap=%lu biggest=%lu\n",
                modeName(captureInfo.mode), (unsigned long)sampleRate(recordingQuality),
                (unsigned long)(view.startedMs - activationMs), unsigned(nominalCue),
                (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMaxAllocHeap());
        }
    }
    if (status == RecordState::Saving) quick.advance(CapturePhase::Finalizing);
    if (status == RecordState::Saved || status == RecordState::Error) {
        led.cancelAnimation(RgbOwner::RecordEvent);
        const auto take = recorder.view();
        Serial.printf("RECORD ended bytes=%lu drops=%lu reason=%s saved=%d\n",
            (unsigned long)take.bytes, (unsigned long)take.dropped,
            stopName(recorder.reason()), status == RecordState::Saved);
        if (!take.bytes && recorder.issue() == RecordIssue::Empty
            && (recorder.reason() == StopReason::Release || recorder.reason() == StopReason::Toggle)) {
            returnFromCapture();
            return;
        }
        space = storage.space();
        power.release(PowerOwner::Capture);
        quick.advance(status == RecordState::Saved ? CapturePhase::Saved : CapturePhase::Error);
        savedAt = now;
        returningAfterTake = true;
        returnAt = now + (status == RecordState::Saved ? settings.display.savedMs : 2400);
        if (status == RecordState::Saved) {
            if (captureInfo.mode == CaptureMode::Manual || settings.capture.led)
                emitRgb(RgbEvent::RecordSaved, now, &settings.led.saved);
            if (settings.recordingSound.stop)
                sound.feedback(settings.recordingSound.stopProfile, FeedbackCue::Stop, settings.recordingSound.volume);
        } else if (settings.uiSound) sound.play(Cue::Error);
    }
}

bool App::quickAllowed() const {
    const bool configuring = screen == Screen::Controls && (control == ControlPage::Quick
        || control == ControlPage::Hold || control == ControlPage::Toggle
        || control == ControlPage::Hardware || control == ControlPage::ButtonTest
        || control == ControlPage::Duration || control == ControlPage::QuickDisplay
        || control == ControlPage::MenuLayout || control == ControlPage::Carousel || hardwareReturn >= 0);
    const bool interactive = !configuring && screen != Screen::MenuPreview && screen != Screen::Boot && screen != Screen::Edit && screen != Screen::Clock
        && screen != Screen::Brightness && screen != Screen::Assign && screen != Screen::Confirm && screen != Screen::Recording
        && screen != Screen::Storage && screen != Screen::DashboardSettings && screen != Screen::DashboardPreview
        && !timeEditing() && !networkEditing() && !rgbEditing()
        && !(screen == Screen::Mmx && (mmxPage == MmxPage::Edit || mmxPage == MmxPage::Permission));
    return interactive && !session && !recovering && !ledTesting && !displayPreview
        && (!power.dark() || (capabilities.keyboardStandby && settings.power.captureWakes));
}

bool App::handleQuick(const Key& key, uint32_t now) {
    const auto& capture = settings.capture;
    const bool initialized = capabilities.btnG0 && uiAvailable && !bootError && screen != Screen::Boot && !recovering;
    g0.sample(key.g0, initialized, now, capture.debounceMs);
    if (screen == Screen::Controls && control == ControlPage::ButtonTest) {
        if (g0.pressed || g0.released || now - diagnosticRefresh >= 100) {
            dirty = true;
            diagnosticRefresh = now;
        }
        if (g0.down) power.activity(now);
    }
    if (g0.pressed && capture.g0Mode == G0Mode::Wake && settings.power.captureWakes && !session) {
        if (power.dark()) wakeDashboard(key, now);
        else power.wake(now);
    }
    PhysicalKeys inputs = key.physical;
    if (g0.armed && g0.down && (capture.g0Mode == G0Mode::Hold || capture.g0Mode == G0Mode::Toggle))
        inputs.held |= keyBit(BtnG0);
    // Ordinary characters and Fn editor commands belong to the document.
    const bool noteInput = (screen==Screen::Notes && notebook->typing()) || radioTyping()
        || (screen==Screen::Metronome && (beatPage==BeatPage::Name || beatPage==BeatPage::Bpm));
    if (noteInput) inputs.held &= keyBit(BtnG0);
    const bool allowed = quickAllowed() && !(alertOverlay && key.space);
    const auto action = quick.tick(inputs, capture, now, allowed,
        power.state() == PowerState::Standby);
    switch (action) {
        case QuickAction::StartHold: beginRecording(CaptureMode::Hold); return true;
        case QuickAction::StartToggle: beginRecording(CaptureMode::Toggle); return true;
        case QuickAction::Release: stopRecording(StopReason::Release); return true;
        case QuickAction::StopToggle: stopRecording(StopReason::Toggle); return true;
        default: break;
    }
    if (noteInput || !allowed || !capture.enabled || key.enter || (key.physical.fresh & keyBit(DelKey))) return false;
    const auto reserved = [&](Hotkey hotkey) {
        return hotkey.withFn ? key.physical.holding(hotkey) : key.physical.down(hotkey.id);
    };
    return (capture.holdEnabled && reserved(capture.binding(CaptureMode::Hold)))
        || (capture.toggleEnabled && reserved(capture.binding(CaptureMode::Toggle)));
}

void App::loadPage(size_t offset, int cursor) {
    library = storage.page(offset);
    if (offset > 0 && !library.count) library = storage.page(offset >= PageSize ? offset - PageSize : 0);
    selected = library.count ? constrain(cursor, 0, int(library.count - 1)) : 0;
    dirty = true;
}

void App::refreshLibrary() {
    if (music.active) {
        if (storage.ready()) music.scan();
        else { music.close(); music.error = "SD unavailable"; }
    } else {
        const auto at = library.count ? storage.locate(library.entries[selected].id, library.start + selected) : 0;
        loadPage(at - at % PageSize, at % PageSize);
    }
    dirty = true;
}

bool App::moveNote(int by) {
    if (!library.count) return false;
    const size_t at = LibraryNavigation::step(library.start + selected, library.total, by);
    if (at - at % PageSize != library.start) loadPage(at - at % PageSize, at % PageSize);
    else selected = at % PageSize;
    dirty = true;
    return true;
}

void App::beginPlaying() {
    if (music.active ? (!music.count || music.scanning()) : !library.count) return;
    if (music.active && music.enter()) { dirty = true; return; }
    stopMmx("Stopped for local playback");
    sound.cancel();
    setIdleCpu(false);
    char path[256];
    if (music.active) music.path(path);
    if (!(music.active ? player.openMusic(path) : player.open(library.entries[selected].id))) {
        player.close();
        notice("PLAY ERROR", player.error, Screen::Library);
        return;
    }
    lastPlay = player.state();
    reel = 0;
    show(Screen::Player);
}

void App::rememberMenu(uint32_t now) {
    // One checkpoint for a settled selection. Never write on each key event.
    auto& layout = settings.menuLayout;
    if (!menuWritePending || !layout.remember || screen != Screen::Home || session || alertOverlay
        || recovering || mmxActive() || netJobActive || power.dark() || menuMotion.direction
        || power.idleSeconds(now) < 3 || (lastMenuWrite && now - lastMenuWrite < 30000)
        || !storage.ready()) return;
    menuWritePending = false;
    const auto previous = layout.last;
    if (tile == int(MenuItem::Sync) || previous == tile) return;
    layout.last = tile;
    lastMenuWrite = now;
    if (!persist()) layout.last = previous;
}

void App::openTile() {
    switch (MenuItem(tile)) {
        case MenuItem::Record: beginRecording(); break;
        case MenuItem::Library:
            if (recovering) {
                notice("RECOVERY ACTIVE", "Retry after the SD scan", Screen::Home);
            } else {
                show(Screen::Library);
            }
            break;
        case MenuItem::Sync: show(Screen::Planned); break;
        case MenuItem::Network: openNetwork(NetPage::Home); break;
        case MenuItem::Settings: show(Screen::Settings); break;
        case MenuItem::About: case MenuItem::Diagnostics:
            infoPage = tile == int(MenuItem::Diagnostics) ? 1 : 0;
            aboutFromSettings = false;
            show(Screen::About);
            break;
        case MenuItem::Mmx: openMmx(); break;
        case MenuItem::Stopwatch: openTimePage(TimePage::Watch); break;
        case MenuItem::Alarm: openTimePage(TimePage::Alarms); break;
        case MenuItem::Timer: openTimePage(TimePage::Countdown); break;
        case MenuItem::Clock: show(Screen::Dashboard); break;
        case MenuItem::Rgb: openRgbStudio(); break;
        case MenuItem::TimeStatus: openTimePage(TimePage::Dashboard); break;
        case MenuItem::Alerts: openTimePage(TimePage::Notifications); break;
        case MenuItem::Reactor:
            reactorDraft = settings.reactorPrefs;
            reactorPage = reactorRow = 0;
            show(Screen::Reactor);
            break;
        case MenuItem::Notes: openNotes(); break;
        case MenuItem::Metronome:
            beatPage=BeatPage::Main; beatRow=0; beatTap={}; beatEvent={};
            show(Screen::Metronome); break;
        case MenuItem::Radio: radioTransition(true); break;
        case MenuItem::Connect: openConnect(false); break;
        case MenuItem::Count: break;
    }
}

void App::edit(Edit target) {
    editing = target;
    editorCancel = false;
    switch (target) {
        case Edit::Title: strcpy(entry, library.entries[selected].title); break;
        case Edit::Category: strcpy(entry, library.entries[selected].category); break;
        case Edit::Device: strcpy(entry, settings.name); break;
        case Edit::Seconds:
        case Edit::Milliseconds:
        case Edit::Rgb: break;
    }
    show(Screen::Edit);
}

void App::saveEdit() {
    if (editing == Edit::Seconds || editing == Edit::Milliseconds || editing == Edit::Rgb) {
        const bool numeric = editing != Edit::Rgb;
        const auto length = strlen(entry);
        const char* digits = numeric ? "0123456789" : "0123456789abcdefABCDEF";
        const bool valid = length && strspn(entry, digits) == length && (numeric ? length <= 5 : length == 6);
        const unsigned long value = valid ? strtoul(entry, nullptr, numeric ? 10 : 16) : 0;
        if (!valid || (numeric && (!timerEdit || value < timerMin || value > timerMax))) {
            message = numeric ? "Value outside allowed range" : "Enter six hex digits";
            return;
        }
        const auto previous = numeric ? *timerEdit : 0;
        if (numeric) *timerEdit = value;
        else {
            auto& ledEvent = settings.led.event(editingLed);
            ledEvent.custom = value;
            ledEvent.palette = 7;
        }
        show(Screen::Controls);
        if (!persist() && numeric) *timerEdit = previous;
        return;
    }
    const bool noteEdit = editing == Edit::Title || editing == Edit::Category;
    if (editing == Edit::Title || editing == Edit::Device) {
        if (strspn(entry, " ") == strlen(entry)) {
            message = "Enter a name";
            return;
        }
    }
    if (noteEdit) {
        auto note = library.entries[selected];
        strcpy(editing == Edit::Title ? note.title : note.category, entry);
        stopMmx("Stopped to update voice library");
        if (!storage.edit(note)) {
            message = "Could not save note metadata";
            return;
        }
        library.entries[selected] = note;
        show(Screen::Note);
    } else {
        if (editing == Edit::Device) strcpy(settings.name, entry);
        show(Screen::Controls);
        persist();
    }
    playCue(Cue::Confirm);
}

void App::cancelEdit() {
    show(editing == Edit::Title || editing == Edit::Category ? Screen::Note : Screen::Controls);
}

void App::openBrightness(int direction) {
    brightnessDraft.begin(settings.brightness);
    brightnessDraft.adjust(direction);
    show(Screen::Brightness);
}

void App::handleBrightness(const Key& key) {
    if (key.back) {
        settingsTrace(SettingsEvent::Cancel);
        show(Screen::Controls);
    } else if (key.enter) {
        const auto previous = settings.brightness;
        settings.brightness = brightnessDraft.value();
        if (previous == settings.brightness || persist()) show(Screen::Controls);
        else settings.brightness = previous;
    } else if (key.x || key.y) {
        brightnessDraft.adjust(key.x ? key.x : -key.y);
        message = nullptr;
        settingsTrace(SettingsEvent::ValueChanged);
    }
}

void App::handleClock(const Key& key) {
    if (key.tab) {
        if (clockChanged || memcmp(&displayDraft,&settings.clockDisplay,sizeof(displayDraft))) {
            message = "Save edits first";
            return;
        }
        phoneRow = 0;
        phoneAsk = false;
        show(Screen::Phone);
        return;
    }
    constexpr int Fields = 15;
    if (key.back) {
        settingsTrace(SettingsEvent::Cancel);
        show(clockReturn);
        return;
    }
    if (key.enter) {
        const auto previous = settings.clockCheckpoint();
        if (clockChanged && !settings.setClock(clockDraft)) { message = "Date or offset outside range"; return; }
        settings.clockDisplay = displayDraft;
        if (persist()) {
            if (clockChanged) {
                saveClock(true);
                time.clockChanged();
                netTimeCandidate = 0;
                if (netJobActive) cancelNetJob();
            }
            show(clockReturn);
        } else settings.restoreClock(previous);
        return;
    }
    if (key.x) clockField = (clockField + key.x + Fields) % Fields;
    if (!key.y) return;
    settingsTrace(SettingsEvent::ValueChanged);
    const int direction = -key.y;
    if (clockField < 7) {
        const bool coarse = key.physical.down(ShiftKey);
        const int steps = !coarse ? 1 : clockField == 6 ? 15 : clockField == 2 ? 10 : 1;
        for (int step = 0; step < steps; ++step) adjustDate(clockDraft, clockField, direction);
        clockChanged = true;
        return;
    }
    auto& prefs = displayDraft;
    switch (clockField) {
        case 7: prefs.date = DateFormat((int(prefs.date) + direction + int(DateFormat::Count)) % int(DateFormat::Count)); break;
        case 8: prefs.time = TimeFormat((int(prefs.time) + direction + int(TimeFormat::Count)) % int(TimeFormat::Count)); break;
        case 9: prefs.style = ClockStyle((int(prefs.style) + direction + int(ClockStyle::Count)) % int(ClockStyle::Count)); break;
        case 10: prefs.clock = !prefs.clock; break;
        case 11: prefs.battery = !prefs.battery; break;
        case 12: prefs.storage = !prefs.storage; break;
        case 13: prefs.power = !prefs.power; break;
        case 14: prefs.quality = !prefs.quality; break;
    }
}

void App::handle(Key key) {
    dirty = true;
    if (settingsScreen(screen)) {
        const uint8_t action = key.enter ? 1 : key.back ? 2 : key.x < 0 ? 3 : key.x > 0 ? 4 :
            key.y < 0 ? 5 : key.y > 0 ? 6 : key.erase ? 7 : key.tab ? 8 : key.text ? 9 : 0;
        settingsTrace(SettingsEvent::Input, action);
    }
    const char c = tolower(static_cast<unsigned char>(key.text));
    if (screen == Screen::Recording && session && !returningAfterTake && lastBrightness <= MinLcdBrightness
        && settings.power.anyKeyWakes && !key.enter && !key.back && !key.space && c != 'p') {
        captureDisplaySince = millis();
    }
    switch (screen) {
        case Screen::Metronome: handleBeat(key); break;
        case Screen::Notes: handleNotes(key); break;
        case Screen::Radio: handleRadio(key); break;
        case Screen::RadioTransition:
            if (radioEntering && key.back) show(Screen::Home);
            break;
        case Screen::Connect: handleConnect(key); break;
        case Screen::Boot:
            if (key.enter || key.back) {
                sound.cancel();
                apply();
                openStartup();
                wakeRelease.consume(key.physical.held);
            }
            break;
        case Screen::MenuPreview:
        case Screen::Home: {
            const bool preview = screen == Screen::MenuPreview;
            if (preview && key.back) { openControls(ControlPage::MenuLayout); controlIndex = 3; break; }
            if (!preview && key.back && (key.physical.fresh & keyBit(0))) { show(Screen::Dashboard); break; }
            if (preview && key.enter) { saveLayout(); break; }
            if (key.tab || key.x || key.y || key.back) {
                const int delta = key.tab ? (key.physical.down(ShiftKey) ? -1 : 1) : 0;
                auto& index = preview ? previewTile : tile;
                const auto& layout = preview ? layoutDraft : settings.menuLayout;
                const int next = menuMotion.move(layout, index, key.x, key.y, delta, key.back, millis());
                if (index != next) {
                    if (menuMotion.direction && ESP.getMaxAllocHeap() < 8192) menuMotion.cancel();
                    if (!preview) menuWritePending = layout.remember;
                    playCue(Cue::Navigate);
                    index = next;
                }
                break;
            }
            if (preview) break;
            if (c == 'r') tile = int(MenuItem::Record);
            if (c == 'l') tile = int(MenuItem::Library);
            if (c == 's') tile = int(MenuItem::Settings);
            if (key.enter || c == 'r' || c == 'l' || c == 's') {
                menuWritePending = settings.menuLayout.remember;
                openTile();
            }
            break;
        }
        case Screen::Recording: {
            const auto state = recorder.state();
            if (!preparing && (state == RecordState::Saved || state == RecordState::Error)) {
                if (key.back || key.enter) returnFromCapture();
                if (c == 'l') {
                    returnFromCapture();
                    power.wake(millis());
                    music.active = false;
                    loadPage(0, 0);
                    show(Screen::Library);
                }
            } else if (key.enter || key.back) {
                stopRecording(StopReason::Manual);
            } else if (!preparing && captureInfo.mode == CaptureMode::Manual && (key.space || c == 'p')) {
                recorder.pause(state == RecordState::Recording);
            }
            break;
        }
        case Screen::Library:
            if (key.back) {
                if (!music.active || !music.back()) show(Screen::Home);
            } else if (key.x) {
                music.close();
                music.active = !music.active;
                refreshLibrary();
            } else if (music.active) {
                if (music.scanning()) break;
                if (key.y) music.index = LibraryNavigation::step(music.index, music.count, key.y);
                else if (key.enter || c == 'p') beginPlaying();
            } else if (library.count) {
                if (key.y) { if (moveNote(key.y)) playCue(Cue::Navigate); }
                else if (c == 'p') beginPlaying();
                else if (key.enter) { showSha = false; noteAction = 0; show(Screen::Note); }
            }
            break;
        case Screen::Note:
            if (showSha) {
                if (key.back || key.enter || c == 'i') showSha = false;
                break;
            }
            if (key.back) show(Screen::Library);
            else if (key.x || key.y) noteAction = (noteAction + (key.x ? key.x : key.y) + 5) % 5;
            else if ((key.enter && noteAction == 0) || c == 'p') beginPlaying();
            else if ((key.enter && noteAction == 1) || c == 'r') edit(Edit::Title);
            else if ((key.enter && noteAction == 2) || c == 'c') edit(Edit::Category);
            else if ((key.enter && noteAction == 3) || c == 'i') showSha = true;
            else if ((key.enter && noteAction == 4) || c == 'x') {
                confirmation = Confirm::Delete;
                show(Screen::Confirm);
            }
            break;
        case Screen::Player:
            if (key.back) {
                player.close();
                show(Screen::Library);
                if (volumeDirty) { persist(); volumeDirty = false; }
            } else if (key.space || key.enter) {
                sound.cancel();
                player.toggle();
            } else if (key.x) {
                sound.cancel();
                player.seek(10 * key.x);
            } else if (key.y || c == '[' || c == ']') {
                const int by = key.y ? key.y : c == '[' ? -1 : 1;
                if (music.active) {
                    if (music.track(by)) { player.close(); beginPlaying(); }
                    break;
                }
                const int position = int(library.start) + selected + by;
                if (position >= 0 && position < int(library.total)) {
                    player.close();
                    if (moveNote(by)) beginPlaying();
                    else show(Screen::Library);
                }
            } else if (c == '-' || c == '+' || c == '=') {
                if (usbAudio::selected()) { usbAudio::adjust(c == '-' ? -1 : 1); break; }
                settings.volume = constrain(int(settings.volume) + (c == '-' ? -16 : 16), 0, 255);
                M5Cardputer.Speaker.setVolume(settings.volume);
                volumeDirty = true;
            }
            break;
        case Screen::Settings:
            if (key.back) show(Screen::Home);
            else if (key.y) {
                setting = (setting + key.y + SettingCount) % SettingCount;
                playCue(Cue::Navigate);
            } else if (key.enter) {
                hardwareReturn = -1;
                switch (setting) {
                    case 0: openControls(ControlPage::Backlight); break;
                    case 1: openClock(Screen::Settings); break;
                    case 2: openControls(ControlPage::Quick); break;
                    case 3: openControls(ControlPage::Quality); break;
                    case 4: openControls(ControlPage::SoundFeedback); break;
                    case 5: openControls(ControlPage::Led); break;
                    case 6: openControls(ControlPage::Power); break;
                    case 7: openStorage(); break;
                    case 8: openControls(ControlPage::Device); break;
                    case 9: infoPage = 0; aboutFromSettings = true; show(Screen::About); break;
                    case 10: openDashboardSettings(); break;
                    case 11: openTimePage(TimePage::Utilities); break;
                    case 12: openConnect(true); break;
                }
            }
            break;
        case Screen::About:
            if (key.back) show(aboutFromSettings ? Screen::Settings : Screen::Home);
            else if (c == 'q') infoPage = 2;
            else if (key.enter || key.x) infoPage = (infoPage + (key.x < 0 ? 2 : 1)) % 3;
            break;
        case Screen::Storage: handleStorage(key); break;
        case Screen::Phone: handlePhone(key); break;
        case Screen::Clock: handleClock(key); break;
        case Screen::Time: handleTime(key); break;
        case Screen::Network: handleNetwork(key); break;
        case Screen::Reactor: handleReactor(key); break;
        case Screen::Rgb: handleRgb(key); break;
        case Screen::Mmx: handleMmx(key); break;
        case Screen::Dashboard: case Screen::DashboardPreview: handleDashboard(key); break;
        case Screen::DashboardSettings: handleDashboardSettings(key); break;
        case Screen::Brightness: handleBrightness(key); break;
        case Screen::Planned:
            if (key.enter || key.back) show(Screen::Home);
            break;
        case Screen::Controls: handleControls(key); break;
        case Screen::Assign: handleAssignment(key); break;
        case Screen::Edit: {
            const size_t length = strlen(entry);
            if (key.back || (key.enter && editorCancel)) cancelEdit();
            else if (key.tab) editorCancel = !editorCancel;
            else if (key.enter) saveEdit();
            else if (key.erase && length) { entry[length - 1] = 0; message = nullptr; }
            else if (key.text && length < TextMax) { entry[length] = key.text; entry[length + 1] = 0; message = nullptr; }
            break;
        }
        case Screen::Confirm:
            if (key.x || key.y) { confirmSelected = !confirmSelected; break; }
            key.back = key.back || (key.enter && !confirmSelected);
            key.enter = key.enter && !key.back;
            if (confirmation == Confirm::Delete) {
                if (key.back) show(Screen::Note);
                else if (key.enter) {
                    PowerManager::Lease lease(power, PowerOwner::Storage);
                    stopMmx("Stopped to update voice library");
                    if (!storage.erase(library.entries[selected].id)) {
                        notice("DELETE INCOMPLETE", "Use Storage > Run Recovery", Screen::Library);
                    } else {
                        loadPage(library.start, selected);
                        space = storage.space();
                        playCue(Cue::Confirm);
                        show(Screen::Library);
                    }
                }
            } else if (confirmation == Confirm::LayoutDefaults) {
                if (key.enter) layoutDraft = {};
                show(Screen::Controls);
                if (key.enter) message = "Defaults ready / TAB Save";
            } else if (confirmation == Confirm::FeedbackDefaults) {
                if (key.enter) {
                    const PowerSettings defaults;
                    settings.recordingSound = RecordingSoundSettings{};
                    settings.display = DisplaySettings{};
                    settings.led = LedSettings{};
                    settings.power.autoDim = defaults.autoDim;
                    settings.power.dimSeconds = defaults.dimSeconds;
                    settings.power.offSeconds = defaults.offSeconds;
                    settings.power.anyKeyWakes = defaults.anyKeyWakes;
                    settings.brightness = Config::DefaultBrightness;
                    show(Screen::Controls);
                    persist();
                } else if (key.back) show(Screen::Controls);
            } else if (key.back) show(Screen::Controls);
            else if (key.enter) {
                settings.reset();
                show(Screen::Controls);
                apply();
                persist();
                playCue(Cue::Confirm);
            }
            break;
        case Screen::Error:
            if (key.enter || key.back) show(returnScreen);
            break;
    }
}

void App::draw() {
    const uint32_t now = millis();
    if (screen == Screen::RadioTransition && !alertOverlay) {
        const auto elapsed = now - radioTransitionAt;
        constexpr unsigned duration = 640;
        if ((!settings.animation || elapsed >= duration) && !radioJob) {
            if (radioEntering) openRadio();
            else { ui.radioDisplay(false); show(Screen::Home); }
        } else if (dirty || now - refresh >= 40) {
            ui.boot(1, std::min<uint32_t>(elapsed * 100 / duration, 100));
            dirty = false;
            refresh = now;
        }
        return;
    }
    if (screen == Screen::Boot && (dirty || now - refresh >= 40)) {
        const auto elapsed = now - started;
        if (!settings.animation || elapsed > 2100) {
            if (sound.active() && !bootError) {
                if (dirty) ui.boot(1, 100);
                dirty = false;
                refresh = now;
                return;
            }
            apply();
            if (bootError) notice("HARDWARE CHECK", bootError, Screen::Home);
            else openStartup();
        } else {
            M5Cardputer.Display.setBrightness(std::min<uint32_t>(settings.brightness, elapsed * settings.brightness / 390));
            const bool corners = elapsed < 220;
            ui.boot(corners ? 0 : 1, corners ? elapsed * 100 / 220 : (elapsed - 220) * 100 / 1880);
            refresh = now;
            dirty = false;
        }
    }
    if (dirty && screen != Screen::Boot) {
        const auto& q = settings.capture;
        ui.status(settings, storage.ready(), q.enabled && (q.holdEnabled || q.toggleEnabled)
            && capabilities.keyboardStandby && storage.ready() && !recovering
            && (!settings.power.lowBattery || !battery.status().critical));
    }
    if (alertOverlay) { menuMotion.cancel(); drawAlert(dirty); dirty = false; return; }
    if (dashboardVisible()) { drawDashboard(dirty); dirty = false; return; }
    if (screen == Screen::Recording && !showingSaveScreen(now)) {
        if (!saveFrameCleared) { ui.blank(); saveFrameCleared = true; }
        return;
    }
    if (screen == Screen::Recording && (dirty || now - refresh >= 85)) {
        const auto state = preparing ? RecordState::Preparing : recorder.state();
        const auto take = preparing ? RecordingView{} : recorder.view();
        ui.recording(state, preparing ? RecordIssue::None : recorder.issue(), take,
            captureInfo, recordingQuality, preparing ? StopReason::None : recorder.reason(), space, settings.display,
            storage.lastIssue(), dirty || take.dropped != lastDropped);
        lastDropped = take.dropped;
        dirty = false;
        refresh = now;
    }
    if (screen == Screen::Player && (dirty || now - refresh >= 95)) {
        if (player.state() == PlayState::Playing) ++reel;
        ui.player(library.entries[selected], player, settings.volume, reel, dirty);
        dirty = false;
        refresh = now;
    }
    if (screen == Screen::Connect) {
        if (dirty || now - refresh >= 500) {
            ui.connect(usb, settings.fullUsb, storage.ready(), message);
            dirty = false;
            refresh = now;
        }
        return;
    }
    if (screen==Screen::Metronome) { drawBeat(); return; }
    if (screen == Screen::Time) { drawTime(dirty); dirty = false; return; }
    if (screen == Screen::Network) { if (dirty) drawNetwork(); dirty = false; return; }
    if (screen == Screen::Reactor) { drawReactor(); dirty = false; return; }
    if (screen == Screen::Rgb) { drawRgb(dirty); dirty = false; return; }
    if (screen == Screen::Mmx) { drawMmx(); dirty = false; return; }
    if (screen == Screen::Home || screen == Screen::MenuPreview) {
        const bool preview = screen == Screen::MenuPreview;
        const int index = preview ? previewTile : tile;
        const auto& layout = preview ? layoutDraft : settings.menuLayout;
        if (layout.carousel) {
            if (!dirty && !menuMotion.due(now, layout.speed)) return;
            const auto offset = menuMotion.offset(now, layout.speed);
            ui.carousel(index, layout, offset, dirty, preview);
        } else if (dirty) ui.home(index, space, preview);
        dirty = false;
        return;
    }
    if (!dirty) return;
    dirty = false;
    switch (screen) {
        case Screen::Library: ui.library(library, selected, message, settings.clockDisplay, music); break;
        case Screen::Note: ui.note(library.entries[selected], showSha, noteAction, settings.clockDisplay); break;
        case Screen::Settings: ui.settings(setting, message); break;
        case Screen::DashboardSettings: drawDashboardSettings(); break;
        case Screen::About: ui.about(infoPage, storage.deviceId(), space); break;
        case Screen::Planned: ui.notice("SYNC", FutureIntegration::availability(), "This device works offline"); break;
        case Screen::Controls: drawControls(); break;
        case Screen::Assign:
            ui.assignment(assigning, settings.capture.binding(assigning), candidate, message);
            break;
        case Screen::Storage: drawStorage(); break;
        case Screen::Brightness: ui.brightnessEditor(brightnessDraft.value(), message); break;
        case Screen::Notes: ui.notesView(*notebook,settings.notePrefs); break;
        case Screen::Radio: ui.radioView(*radioApp,radioLink(),usbAudio::selected() ? usbAudio::volume()*255/100 : settings.volume,radioPlayer?player.kbps:0,
            radioJob && radioJob->kind==radio::JobKind::Stream ? radioJob->secure.load() : radioApp->secure); break;
        case Screen::Phone: drawPhone(); break;
        case Screen::Clock:
            ui.dateEditor(clockDraft, displayDraft, clockField, message ? message : clockChanged ? "Edited clock"
                : settings.clockEstimated() ? "Estimated after restart" : settings.clockKnown() ? "Set this session" : "Time unknown");
            break;
        case Screen::Edit:
            ui.editor(EditTitles[static_cast<int>(editing)], entry,
                editing == Edit::Seconds ? "Seconds / 0 disables the limit"
                : editing == Edit::Milliseconds ? "Duration in milliseconds"
                : editing == Edit::Rgb ? "RRGGBB, e.g. FF394F" : "Type on the keyboard", message, editorCancel);
            break;
        case Screen::Confirm:
            if (confirmation == Confirm::Delete) {
                char title[31];
                snprintf(title, sizeof(title), "%.30s", library.entries[selected].title);
                ui.confirm("DELETE NOTE?", title, "DELETE", confirmSelected);
            } else if (confirmation == Confirm::FeedbackDefaults) {
                ui.confirm("RESET FEEDBACK?", "Restore feedback defaults", "RESET", confirmSelected);
            } else if (confirmation == Confirm::LayoutDefaults) {
                ui.confirm("RESET MENU LAYOUT?", "Only the menu draft will reset", "RESET", confirmSelected);
            } else ui.confirm("RESET SETTINGS?", "Restore default app settings", "RESET", confirmSelected);
            break;
        case Screen::Error: ui.notice(errorTitle, errorDetail, "See test notes if this repeats", true); break;
        default: break;
    }
}

bool App::showingSaveScreen(uint32_t now) const {
    return !returningAfterTake || lastRecord != RecordState::Saved || now - savedAt < settings.display.savedMs;
}

void App::updatePower(uint32_t now) {
    if (screen == Screen::Boot) return;
    power.release(PowerOwner::Boot);
    if (beatRun || screen == Screen::Player || radioActive()) power.acquire(PowerOwner::Playback);
    else power.release(PowerOwner::Playback);
    if (sound.active() || returningAfterTake || ledTesting || displayPreview) power.acquire(PowerOwner::Feedback);
    else power.release(PowerOwner::Feedback);
    returnDashboardOnIdle(now);
    const bool watch = dashboardVisible();
    const bool criticalClock = watch && battery.status().critical;
    const auto& clockPrefs = screen == Screen::DashboardPreview ? dashboardDraft : settings.dashboard;
    if (watch && screen == Screen::Dashboard)
        power.tickDashboard(settings.power, clockPrefs.timeout, clockPrefs.alwaysOn, criticalClock, now);
    else power.tick(settings.power, now, ((screen==Screen::Radio && radioPlayer && radioApp->store.screenOff) || (beatRun && settings.metronome.current.v[metro::ScreenOff])) && !alertOverlay);

    if (reacting) updateReactor(now);
    currentLed = settings.led;
    if (ledTesting) currentLed.event(editingLed).enabled = true;
    LedState state = power.state() == PowerState::Standby && !capabilities.rgbSharesBacklight
        ? LedState::Standby : LedState::Idle;
    const auto normal = reacting ? uint8_t(reactorDraft[reactor::Brightness]*255/100) : watch ? clockPrefs.brightness : screen == Screen::Brightness ? brightnessDraft.value() : settings.brightness;
    uint8_t target = criticalClock ? 0 : power.brightness(normal, watch ? 0 : settings.display.standbyBrightness);
    bool continuous = false;
    bool dimFallback = false;
    if (session) {
        const auto rec = preparing ? RecordState::Preparing : recorder.state();
        const bool enabled = capabilities.rgbPin >= 0 && (captureInfo.mode == CaptureMode::Manual || settings.capture.led);
        currentLed.start.enabled &= enabled;
        currentLed.active.enabled &= captureInfo.led;
        currentLed.saved.enabled &= enabled;
        currentLed.error &= enabled;
        target = PowerManager::recordingBrightness(settings.display, captureInfo.mode, settings.brightness,
            priorBrightness, now - captureDisplaySince);
        const auto mode = captureInfo.mode == CaptureMode::Hold ? settings.display.hold : settings.display.toggle;
        dimFallback = captureInfo.mode != CaptureMode::Manual && mode == DisplayMode::KeepState && target < 255;
        switch (rec) {
            case RecordState::Preparing: state = LedState::Prepare; break;
            case RecordState::Recording: state = LedState::Recording; break;
            case RecordState::Paused: state = LedState::Paused; break;
            case RecordState::Saving: state = LedState::Finalizing; break;
            case RecordState::Saved: state = LedState::Saved; break;
            case RecordState::Error: state = LedState::Error; break;
            default: break;
        }
        continuous = !target && rec == RecordState::Recording && !capabilities.rgbSharesBacklight && !battery.status().critical
            && visibleEvent(currentLed.active);
        if (rec == RecordState::Saved || rec == RecordState::Error) {
            target = showingSaveScreen(now) ? (target ? target : MinLcdBrightness) : 0;
            dimFallback = false;
        } else if (!target && !continuous) {
            target = MinLcdBrightness;
            dimFallback = true;
        }
    } else if (displayPreview) {
        target = now - displayPreviewAt < 400 ? 0 : settings.brightness;
    }
    led.state(state, now);
    updateRgb(now);

    auto output = led.output(currentLed, now, continuous);
    led.serviceDecoration(output, now);
    output = led.output(currentLed, now, continuous);
    if (capabilities.rgbPin >= 0 && !capabilities.rgbSharesBacklight) led.tick(output, now, true);
    if (continuous && !led.visible()) target = MinLcdBrightness;
    const bool studioBoost = output.owner == RgbOwner::Preview
        ? screen == Screen::Rgb && rgbPage == RgbPage::Preview && rgbDraft.previewBoost
        : !watch && (output.owner == RgbOwner::BootWake || output.owner == RgbOwner::LinkCharge || (output.owner == RgbOwner::Reactor && power.state() == PowerState::Active)) && settings.rgbStudio.eventBoost;
    const bool sharedFeedback = capabilities.rgbPin >= 0 && capabilities.rgbSharesBacklight
        && !dimFallback && output.active && !power.dark() && (output.systemSupply || (studioBoost && target));
    if (sharedFeedback && !criticalClock) target = 255;

    auto brightness = power.fadeTo(target, now, (watch ? clockPrefs.fade : settings.display.fade)
        && !sharedFeedback && !criticalClock);
    // Let the nonblocking RMT clear reach the pixel before lowering shared PWM.
    if (capabilities.rgbSharesBacklight && lastBrightness == 255 && brightness != 255) {
        if (!rgbPowerOffPending && led.visible()) {
            led.powerDown();
            rgbPowerOffPending = true;
            rgbPowerOffAt = now;
        }
        if (rgbPowerOffPending && now == rgbPowerOffAt) brightness = 255;
        else rgbPowerOffPending = false;
    } else rgbPowerOffPending = false;
    if (lastBrightness != brightness) {
        M5Cardputer.Display.setBrightness(brightness);
        if (screen == Screen::Brightness) settingsTrace(SettingsEvent::PreviewApplied);
        if (brightness == 255) rgbSupplySince = now;
        if (brightness && !lastBrightness) dirty = true;
        lastBrightness = brightness;
    }
    if (capabilities.rgbPin >= 0 && capabilities.rgbSharesBacklight)
        led.tick(output, now, !rgbPowerOffPending && brightness == 255 && now - rgbSupplySince >= 10);
    if (!setIdleCpu(power.wantsIdleClock(settings.power) && !mmxActive() && !phonePending) && settings.power.idleClock)
        settings.power.idleClock = false;
}

void App::updateBattery(uint32_t now) {
    const bool audio = beatRun || reacting || session || screen == Screen::Player || radioPlayer || sound.active();
    const bool diagnostics = screen == Screen::Controls && control == ControlPage::BatteryDiagnostics;
    const bool rgb = ledTesting || led.visible() || (power.state() == PowerState::Standby && settings.led.standby);
    battery.context(now, power.batteryLoadSignature(lastBrightness, power.wantsIdleClock(settings.power), rgb),
        audio, settings.battery.estimate);
    if (battery.sampleDue(now, power.dark(), diagnostics)) {
        const bool wasCritical = battery.status().critical;
        const auto previousCharge = battery.status().charge;
        battery.sample(readBattery(), now);
        const auto& status = battery.status();
        if (beatRun && status.critical) stopBeat();
        if (reacting && rgbLowBattery()) stopReactor("Low battery");
        if (batteryHardware.chargeStatus && previousCharge != status.charge) {
            if (status.charge == ChargeSignal::Charging) emitRgb(RgbEvent::ChargeStart, now);
            else if (status.charge == ChargeSignal::Complete) emitRgb(RgbEvent::ChargeFull, now);
        }
        if (wasCritical != status.critical) dirty = true;
        if (settings.power.lowBattery && status.critical && session
            && (preparing || recorder.state() == RecordState::Preparing || recorder.state() == RecordState::Recording
                || recorder.state() == RecordState::Paused)) stopRecording(StopReason::LowBattery);
        const bool warning = status.state == BatteryState::LowBattery || status.state == BatteryState::CriticalBattery;
        if (warning && !lowBattery && settings.battery.warning && !audio && !power.dark()) {
            lowBattery = true;
            playCue(Cue::LowBattery);
        } else if (!warning) lowBattery = false;
    }
    if (diagnostics && !power.dark() && now - batteryDiagnosticsAt >= 1000) {
        batteryDiagnosticsAt = now;
        dirty = true;
    }
}

void App::printBatteryDiagnostics() const {
    const auto& status = battery.status();
    Serial.printf("BAT board=%s raw_mv=%d filtered_mv=%d percent=%d external=%s charge=%s state=%s method=%s "
        "confidence=%s adc=%u hardware_charge=%u vbus=%u measured=%u age_ms=%lu profile=%s critical_guard=%u\n",
        boardName(), status.rawMv, status.filteredMv, status.percentage, externalPowerName(status.external),
        batteryChargeName(status), batteryStateName(status.state), batteryMethod(status, batteryHardware),
        batteryConfidence(status), unsigned(batteryHardware.voltage), unsigned(batteryHardware.chargeStatus),
        unsigned(batteryHardware.externalPower), unsigned(status.measured),
        status.measured ? (unsigned long)(millis() - status.lastValidMs) : 0UL,
        powerName(settings.power.profile), unsigned(status.critical));
}

void App::tick() {
    if (!uiAvailable) { delay(50); return; }
    const uint32_t now = millis();
    if (usbAudio::poll()) dirty = true;
    pollTime(now);
    const bool noteInput = screen == Screen::Notes && notebook->typing();
    const bool beatEntry=screen==Screen::Metronome && (beatPage==BeatPage::Name || beatPage==BeatPage::Bpm);
    const bool typing = beatEntry || noteInput || radioTyping() || screen == Screen::Edit || (screen == Screen::Time && timePage == TimePage::Name)
        || (screen == Screen::Network && netPage == NetPage::Text) || dashboardTyping()
        || (screen == Screen::Rgb && rgbPage == RgbPage::Hex) || (screen == Screen::Mmx && mmxPage == MmxPage::Edit);
    Key key = pollInput(typing);
    if (key.physical.fresh && ambientActive && ambientStopsOnKey) stopAmbient();
    const bool captured = handleQuick(key, now);
    const bool navigation = wakeRelease.permits(key.physical.held);
    const bool ordinary = ordinaryWakeKey(key.physical.fresh);
    // Capture has first refusal. If it owns a printed arrow, its fallback
    // remains navigation even when that letter normally means Add or Lap.
    if (!typing) applyNavigation(key, settings.capture, quickAllowed());
    if (noteInput && !captured && navigation && !power.dark() && !alertOverlay)
        notebook->repeat(key,now);
    if ((screen == Screen::Library || ((screen==Screen::Notes || screen==Screen::Radio) && !typing))
        && !captured && navigation && !power.dark() && !alertOverlay && !key.x) {
        Key held;
        held.physical.fresh = key.physical.held;
        applyNavigation(held, settings.capture, quickAllowed());
        key.y = scroll.repeat(key.y, held.y, now);
    } else if (screen==Screen::Metronome && beatPage==BeatPage::Main && !captured && navigation && !power.dark() && !alertOverlay) {
        Key held;
        held.physical.fresh=key.physical.held;
        applyNavigation(held,settings.capture,quickAllowed());
        if (held.x) key.x=scroll.repeat(key.x,held.x,now);
        else key.y=scroll.repeat(key.y,held.y,now);
    } else if (screen == Screen::Player && !captured && navigation && !power.dark() && !alertOverlay) {
        Key held;
        held.physical.fresh = key.physical.held;
        applyNavigation(held, settings.capture, quickAllowed());
        key.x = scroll.repeat(key.x, held.x, now);
    } else scroll.direction = 0;
    if (!captured && navigation && power.dark()) {
        if (key.enter || (settings.power.anyKeyWakes && ordinary)) wakeDashboard(key, now);
    } else if (!captured && navigation && screen == Screen::Assign) {
        if (key.physical.fresh) settingsTrace(SettingsEvent::Input, key.enter ? 1 : key.back ? 2 : 10);
        handleAssignment(key);
    } else if (!captured && navigation && (key || (dashboardVisible() && ordinary))) {
        power.wake(now);
        if (!alertOverlay || !handleAlert(key)) {
            handle(key);
            // Echo editing input before background services can perform SD or radio work.
            if (noteInput && screen==Screen::Notes && lastBrightness) draw();
        }
    }
    if (key.physical.pressed() && !power.dark()) power.activity(now);
    if (beatRun) serviceBeat();
    if (screen==Screen::Notes) tickNotes(millis());
    tickRadio(millis());
    tickPhone(now);
    if (screen == Screen::Connect || usb.active) tickConnect(now);
    if (screen == Screen::Library && music.tick()) dirty = true;
    if (screen == Screen::Recording) runRecording();
    if (screen == Screen::Player) {
        player.tick();
        if (player.state() != lastPlay) {
            lastPlay = player.state();
            dirty = true;
            if (lastPlay == PlayState::Finished && music.active && music.track(1)) {
                player.close();
                beginPlaying();
            } else if (lastPlay == PlayState::Finished && settings.uiSound) sound.play(Cue::Completed);
            if (lastPlay == PlayState::Error) {
                player.close();
                notice("PLAY ERROR", player.error, Screen::Library);
            }
        }
    }
    if (!recovering && !recoverySeen) {
        recoverySeen = true;
        power.release(PowerOwner::Recovery);
        snprintf(storageResult, sizeof(storageResult), "Recovered %u note(s)", unsigned(recoveryCount.load()));
        if (storage.ready() && screen != Screen::Recording && screen != Screen::Player) space = storage.space();
        if (screen == Screen::Storage || screen == Screen::Home || dashboardVisible()) dirty = true;
    }
    if (ledTesting && now - ledTestAt >= ledTestMs) {
        ledTesting = false;
        led.cancelPreview();
        message = nullptr;
        dirty = true;
    }
    if (displayPreview && now - displayPreviewAt >= 2200) {
        displayPreview = false;
        message = nullptr;
        dirty = true;
    }
    updateTime(now);
    sound.tick();
    updatePower(reacting ? millis() : now);
    updateBattery(now);
    const bool wasLinked = networkAvailability(netSettings, netStatus).dhcp;
    if (!usb.active) networkTick(millis()); // Key handlers may have just advanced the last-use timestamp.
    const bool linked = networkAvailability(netSettings, netStatus).dhcp;
    if (linked != wasLinked) emitRgb(linked ? RgbEvent::NetworkUp : RgbEvent::NetworkDown, now);
    const bool lit = screen != Screen::Boot && lastBrightness;
    const bool standardStatus = !dashboardVisible() && !reacting && screen != Screen::Connect && screen != Screen::Notes;
    if ((power.dark() || alertOverlay) && passwordCursor.visible
        && ((screen == Screen::Network && netPage == NetPage::Text && netField == NetField::Password)
            || (screen == Screen::Mmx && mmxPage == MmxPage::Edit && mmxField == MmxField::Password))) {
        passwordCursor.visible = false;
        dirty = true;
    }
    ui.tickWifi(netStatus.state, netStatus.rssi, networkAvailability(netSettings, netStatus).trusted,
        serverResult.error == NetError::None ? serverResult.https : NetCheck::Fail, standardStatus && lit && !dirty);
    ui.tickBattery(battery.status(), settings.battery, settings.clockDisplay.battery,
        standardStatus && lit && !dirty, lit && !power.dark(), now);
    if (power.dark() || !lastBrightness) {
        if (menuMotion.direction) dirty = true;
        menuMotion.cancel();
    }
    if (screen == Screen::Boot || lastBrightness) draw();
    if (!key.physical.pressed() && !key.g0 && !captured) rememberMenu(millis());
    if (screen != Screen::Boot && lastBrightness && standardStatus) ui.tickClock(settings);
    delay(power.state() == PowerState::Standby ? 8 : power.dark() ? 5 : 2);
}

}
