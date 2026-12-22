#include "UsbAudio.h"
#include "App.h"

#include <algorithm>
#include <cctype>

namespace mnx {
namespace {
constexpr uint32_t Timeouts[] = {0, 5, 10, 15, 30, 60, 120, 300, 600, 900};
constexpr uint32_t Limits[] = {0, 15, 30, 60, 120, 300, 600, 900, 1800, 3600};
constexpr uint32_t EventDurations[] = {100, 250, 500, 1000, 2000, 3000, 5000};
constexpr uint32_t SavedDurations[] = {0, 500, 1000, 2000, 3000, 5000};
constexpr uint32_t Intervals[] = {60, 110, 150, 250, 300, 500, 750, 1000, 2000};
constexpr uint16_t Thresholds[] = {0, 100, 150, 200, 250};
constexpr uint16_t Debounces[] = {5, 15, 25, 40, 60, 100};

constexpr const char* PowerRows[] = {"Power mode", "Auto Power Save", "Dim timeout", "Display off",
    "Standby timeout", "Display wake", "Capture wake", "Return after record", "Idle CPU 80 MHz",
    "Low battery guard", "Standby LED", "Sleep Now", "Hardware sleep", "Battery Monitor"};
constexpr int BatteryMenuRow = sizeof(PowerRows) / sizeof(*PowerRows) - 1;
constexpr const char* BatteryRows[] = {"Battery percentage", "Charging indicator", "Charging animation",
    "Battery voltage", "Low battery warning", "Experimental estimate", "Battery Diagnostics"};
constexpr const char* DiagnosticRows[] = {"Battery percentage", "Raw battery voltage", "Filtered voltage", "External power",
    "Charging status", "Battery state", "Detection method", "Charge confidence", "Hardware charging", "Last valid sample",
    "Power profile", "Print diagnostics"};
constexpr const char* QuickRows[] = {"Quick Capture", "Hold-to-Record", "Toggle-to-Record", "Hardware Button",
    "Debounce", "Display Behavior", "Recording duration", "Return to standby", "Recording LED", "Restore default keys"};
constexpr const char* HoldRows[] = {"Enabled", "Assigned Key", "Hold Threshold", "Maximum Duration", "Audio Quality"};
constexpr const char* ToggleRows[] = {"Enabled", "Assigned Key", "Maximum Duration", "Audio Quality"};
constexpr const char* HardwareRows[] = {"BtnG0 Mode", "Wake from Power Save", "Accidental Press Protection",
    "Recording Display Behavior", "Return After Recording", "Button Diagnostics", "Hold Threshold",
    "Debounce", "Maximum Duration", "Audio Quality", "Sound Feedback", "LED Feedback", "Recording LED"};
constexpr const char* TestRows[] = {"SDK button", "Input gate", "Debounced state", "Presses", "Releases",
    "Hold time", "Last capture to PCM"};
constexpr const char* G0Names[] = {"HOLD TO RECORD", "TOGGLE TO RECORD", "WAKE ONLY", "DISABLED"};
constexpr const char* QualityRows[] = {"Global quality", "Manual record", "Hold capture", "Toggle capture",
    "Active selection", "Storage per minute", "Recording space", "SD free"};
constexpr const char* DurationRows[] = {"Hold limit", "Toggle limit"};
constexpr const char* LedRows[] = {"Start feedback", "Active recording", "Saved feedback",
    "Standby LED", "Error indicator", "Standby / error level", "Feedback Preview", "RGB Studio"};
constexpr const char* SoundRows[] = {"Start Sound", "Start Profile", "Stop Sound", "Stop Profile",
    "Feedback Volume", "Preview Start", "Preview Stop", "Media output", "USB test tone", "USB diagnostics"};
constexpr const char* ProfileRows[] = {"Roger Classic", "Digital Comms", "Retro Chip", "Soft Pulse"};
constexpr const char* EventRows[] = {"Event enabled", "Color", "Brightness", "Pattern", "Duration",
    "Blink interval", "Flash count", "Custom RGB", "Preview / Test"};
constexpr const char* BacklightRows[] = {"Brightness", "Main Menu Layout", "Standby brightness", "Automatic dim", "Dim timeout",
    "Backlight timeout", "Recording timeout", "Wake on keypress", "Wake on capture", "Keep manual LCD on",
    "Save screen", "Fade in / out", "Display Preview"};
constexpr int LayoutRow = 1;
constexpr const char* LayoutRows[] = {"Layout Mode", "Carousel Settings", "Remember Last Selection",
    "Preview Menu Layout", "Restore Defaults"};
constexpr const char* CarouselRows[] = {"Animation", "Animation Speed", "Center Icon Scale", "Side Icon Scale",
    "Loop Navigation", "Show Icon Labels", "Show Position Indicator"};
constexpr uint16_t MenuSpeeds[] = {100, 180, 250};
constexpr uint8_t CenterSizes[] = {56, 60, 64}, SideSizes[] = {42, 44, 48};
constexpr const char* QuickDisplayRows[] = {"Hold Display", "Toggle Display", "Wake Duration", "Waveform",
    "Recording Animation", "Save Screen", "Return to Standby"};
constexpr const char* DeviceRows[] = {"Device name", "Speaker volume", "Startup sound", "UI sounds", "Boot animation",
    "Feedback Preview", "Reset settings"};
constexpr const char* PreviewRows[] = {"START sound", "STOP sound", "START LED", "ACTIVE LED", "SAVED LED",
    "Display fade", "Reset feedback"};

template<typename T, size_t N>
T cycle(T value, const T (&options)[N], int direction) {
    for (size_t i = 0; i < N; ++i) {
        if (value == options[i]) return options[(i + N + direction) % N];
    }
    return direction > 0 ? options[0] : options[N - 1];
}

const char* const* labels(ControlPage page, int& count) {
    switch (page) {
        case ControlPage::Power: count = sizeof(PowerRows) / sizeof(*PowerRows); return PowerRows;
        case ControlPage::Hold: count = sizeof(HoldRows) / sizeof(*HoldRows); return HoldRows;
        case ControlPage::Toggle: count = sizeof(ToggleRows) / sizeof(*ToggleRows); return ToggleRows;
        case ControlPage::Hardware: count = sizeof(HardwareRows) / sizeof(*HardwareRows); return HardwareRows;
        case ControlPage::ButtonTest: count = sizeof(TestRows) / sizeof(*TestRows); return TestRows;
        case ControlPage::Quick: count = sizeof(QuickRows) / sizeof(*QuickRows); return QuickRows;
        case ControlPage::Quality: count = sizeof(QualityRows) / sizeof(*QualityRows); return QualityRows;
        case ControlPage::Duration: count = sizeof(DurationRows) / sizeof(*DurationRows); return DurationRows;
        case ControlPage::Led: count = sizeof(LedRows) / sizeof(*LedRows); return LedRows;
        case ControlPage::SoundFeedback: count = usbAudio::supported() ? 10 : 7; return SoundRows;
        case ControlPage::SoundProfiles: count = sizeof(ProfileRows) / sizeof(*ProfileRows); return ProfileRows;
        case ControlPage::LedEvent: count = sizeof(EventRows) / sizeof(*EventRows); return EventRows;
        case ControlPage::MenuLayout: count = sizeof(LayoutRows) / sizeof(*LayoutRows); return LayoutRows;
        case ControlPage::Carousel: count = sizeof(CarouselRows) / sizeof(*CarouselRows); return CarouselRows;
        case ControlPage::Backlight: count = sizeof(BacklightRows) / sizeof(*BacklightRows); return BacklightRows;
        case ControlPage::QuickDisplay: count = sizeof(QuickDisplayRows) / sizeof(*QuickDisplayRows); return QuickDisplayRows;
        case ControlPage::FeedbackPreview: count = sizeof(PreviewRows) / sizeof(*PreviewRows); return PreviewRows;
        case ControlPage::Device: count = sizeof(DeviceRows) / sizeof(*DeviceRows); return DeviceRows;
        case ControlPage::BatteryMonitor: count = sizeof(BatteryRows) / sizeof(*BatteryRows); return BatteryRows;
        case ControlPage::BatteryDiagnostics: count = sizeof(DiagnosticRows) / sizeof(*DiagnosticRows); return DiagnosticRows;
        case ControlPage::RgbStudio:
        case ControlPage::Dashboard:
        case ControlPage::Network:
        case ControlPage::Time:
        case ControlPage::Storage: break;
    }
    count = 0;
    return nullptr;
}

void timeoutText(char (&value)[22], uint32_t seconds, const char* zero = "Disabled") {
    if (!seconds) snprintf(value, sizeof(value), "%s", zero);
    else if (seconds % 3600 == 0) snprintf(value, sizeof(value), "%lu h", (unsigned long)(seconds / 3600));
    else if (seconds % 60 == 0) snprintf(value, sizeof(value), "%lu min", (unsigned long)(seconds / 60));
    else snprintf(value, sizeof(value), "%lu s", (unsigned long)seconds);
}

void copyValue(char (&value)[22], const char* word) {
    snprintf(value, sizeof(value), "%s", word);
}

void millisecondsText(char (&value)[22], uint32_t milliseconds) {
    if (!milliseconds) copyValue(value, "Off");
    else if (milliseconds >= 1000 && milliseconds % 1000 == 0)
        snprintf(value, sizeof(value), "%lu s", (unsigned long)(milliseconds / 1000));
    else snprintf(value, sizeof(value), "%lu ms", (unsigned long)milliseconds);
}

bool usesInterval(LedPattern pattern) {
    return pattern >= LedPattern::Single && pattern <= LedPattern::Fast;
}

bool usesCount(LedEvent event, LedPattern pattern) {
    return event != LedEvent::Active && (pattern == LedPattern::Slow || pattern == LedPattern::Fast);
}

bool usesDuration(LedEvent event, LedPattern pattern) {
    return event != LedEvent::Active || (pattern >= LedPattern::Single && pattern <= LedPattern::Triple)
        || pattern == LedPattern::Pulse || pattern == LedPattern::FadeIn || pattern == LedPattern::FadeOut;
}

void boolText(char (&value)[22], bool flag) {
    copyValue(value, flag ? "ON" : "OFF");
}

void keyText(char (&value)[22], Hotkey key) { hotkeyName(key, value, sizeof(value)); }

Quality cycleQuality(Quality current, bool allowGlobal, int direction) {
    constexpr Quality withGlobal[] = {Quality::Global, Quality::Low, Quality::Normal, Quality::High};
    constexpr Quality withoutGlobal[] = {Quality::Low, Quality::Normal, Quality::High};
    return allowGlobal ? cycle(current, withGlobal, direction) : cycle(current, withoutGlobal, direction);
}

}

void App::openControls(ControlPage page) {
    control = page;
    controlIndex = 0;
    show(Screen::Controls);
}

void App::saveLayout() {
    const auto previous = settings.menuLayout;
    layoutDraft.last = tile;
    layoutDraft.validate();
    settings.menuLayout = layoutDraft;
    if (!persist()) {
        settings.menuLayout = previous;
        const auto error = message;
        openControls(ControlPage::MenuLayout);
        message = error;
        return;
    }
    menuWritePending = false;
    openControls(ControlPage::Backlight);
    controlIndex = LayoutRow;
    message = "Menu layout saved";
}

void App::handleControls(const Key& key) {
    if (control == ControlPage::MenuLayout && key.tab) { saveLayout(); return; }
    if (key.back) {
        sound.cancel();
        if (ledTesting) { ledTesting = false; led.cancelPreview(); }
        displayPreview = false;
        if (hardwareReturn >= 0 && (control == ControlPage::QuickDisplay || control == ControlPage::Led
                || control == ControlPage::SoundFeedback || control == ControlPage::ButtonTest)) {
            openControls(ControlPage::Hardware);
            controlIndex = hardwareReturn;
            hardwareReturn = -1;
            return;
        }
        switch (control) {
            case ControlPage::FeedbackPreview:
                if (hardwareReturn == 11) { openControls(ControlPage::Led); controlIndex = 6; }
                else { openControls(ControlPage::Device); controlIndex = 5; }
                break;
            case ControlPage::BatteryMonitor: openControls(ControlPage::Power); controlIndex = BatteryMenuRow; break;
            case ControlPage::BatteryDiagnostics: openControls(ControlPage::BatteryMonitor); controlIndex = 6; break;
            case ControlPage::Hold: openControls(ControlPage::Quick); controlIndex = 1; break;
            case ControlPage::Toggle: openControls(ControlPage::Quick); controlIndex = 2; break;
            case ControlPage::Hardware: openControls(ControlPage::Quick); controlIndex = 3; break;
            case ControlPage::Duration: openControls(ControlPage::Quick); controlIndex = 6; break;
            case ControlPage::MenuLayout: openControls(ControlPage::Backlight); controlIndex = LayoutRow; break;
            case ControlPage::Carousel: openControls(ControlPage::MenuLayout); controlIndex = 1; break;
            case ControlPage::QuickDisplay: openControls(ControlPage::Quick); controlIndex = 5; break;
            case ControlPage::LedEvent: openControls(ControlPage::Led); controlIndex = int(editingLed); break;
            case ControlPage::SoundProfiles:
                openControls(ControlPage::SoundFeedback);
                controlIndex = editingSound == FeedbackCue::Start ? 1 : 3;
                break;
            default: show(Screen::Settings); break;
        }
        return;
    }
    if (ledTesting || displayPreview) return;
    if (control == ControlPage::SoundProfiles && (key.text == 'p' || key.text == 'P')) {
        sound.feedback(SoundProfile(controlIndex), editingSound, settings.recordingSound.volume);
        message = "Playing highlighted profile";
        return;
    }
    int count = 0;
    labels(control, count);
    if (count <= 0) { show(Screen::Settings); return; }
    controlIndex = std::max(0, std::min(controlIndex, count - 1));
    if (key.y || key.back) usbSwitchArmed = false;
    if (key.y) {
        controlIndex = (controlIndex + key.y + count) % count;
        message = nullptr;
        return;
    }
    if (!key.enter && !key.x) return;
    const int direction = key.x ? key.x : 1;
    auto& p = settings.power;
    auto& q = settings.capture;
    const auto previousCapture = q;
    const bool previousWake = p.captureWakes;
    auto& l = settings.led;
    auto& d = settings.display;
    auto& soundSettings = settings.recordingSound;
    const auto adjustTime = [&](uint32_t& value, bool duration) {
        if (key.enter) {
            timerEdit = &value;
            timerMin = 0;
            timerMax = MaxCustomSeconds;
            edit(Edit::Seconds);
            snprintf(entry, sizeof(entry), "%lu", (unsigned long)value);
        } else value = duration ? cycle(value, Limits, direction) : cycle(value, Timeouts, direction);
    };
    const auto adjustMilliseconds = [&](uint32_t& value, uint32_t minimum, uint32_t maximum, const uint32_t* presets, int count) {
        if (key.enter) {
            timerEdit = &value;
            timerMin = minimum;
            timerMax = maximum;
            edit(Edit::Milliseconds);
            snprintf(entry, sizeof(entry), "%lu", (unsigned long)value);
        } else {
            int i = 0;
            while (i < count && value != presets[i]) ++i;
            value = i == count ? presets[direction > 0 ? 0 : count - 1] : presets[(i + count + direction) % count];
        }
    };
    switch (control) {
        case ControlPage::Power:
            switch (controlIndex) {
                case 0: p.profile = PowerProfile((int(p.profile) + direction + 3) % 3); break;
                case 1: p.autoStandby = !p.autoStandby; break;
                case 2: adjustTime(p.dimSeconds, false); break;
                case 3: adjustTime(p.offSeconds, false); break;
                case 4: adjustTime(p.standbySeconds, false); break;
                case 5: p.anyKeyWakes = !p.anyKeyWakes; break;
                case 6: p.captureWakes = !p.captureWakes; break;
                case 7: p.returnToStandby = !p.returnToStandby; break;
                case 8: p.idleClock = !p.idleClock; break;
                case 9: p.lowBattery = !p.lowBattery; break;
                case 10:
                    if (capabilities.rgbPin < 0 || capabilities.rgbSharesBacklight) {
                        message = "Standby RGB needs a separate supply";
                        return;
                    }
                    l.standby = !l.standby;
                    break;
                case 11:
                    if (key.enter && capabilities.keyboardStandby) {
                        sound.cancel();
                        power.release(PowerOwner::Feedback);
                        power.standby();
                        if (!power.dark()) message = "Wait for storage to finish";
                    }
                    return;
                case BatteryMenuRow: if (key.enter) openControls(ControlPage::BatteryMonitor); return;
                default: return;
            }
            break;
        case ControlPage::BatteryMonitor: {
            auto& options = settings.battery;
            switch (controlIndex) {
                case 0: options.percentage = !options.percentage; break;
                case 1: options.indicator = !options.indicator; break;
                case 2: options.animation = !options.animation; break;
                case 3: options.voltage = !options.voltage; break;
                case 4: options.warning = !options.warning; break;
                case 5: options.estimate = !options.estimate; break;
                case 6: if (key.enter) openControls(ControlPage::BatteryDiagnostics); return;
            }
            break;
        }
        case ControlPage::BatteryDiagnostics:
            if (key.enter && controlIndex == 11) {
                printBatteryDiagnostics();
                message = "Diagnostics sent to Serial";
            }
            return;
        case ControlPage::Quick:
            switch (controlIndex) {
                case 0: q.enabled = !q.enabled; break;
                case 1: if (key.enter) openControls(ControlPage::Hold); return;
                case 2: if (key.enter) openControls(ControlPage::Toggle); return;
                case 3: if (key.enter) openControls(ControlPage::Hardware); return;
                case 4: q.debounceMs = cycle(q.debounceMs, Debounces, direction); break;
                case 5: if (key.enter) openControls(ControlPage::QuickDisplay); return;
                case 6: if (key.enter) openControls(ControlPage::Duration); return;
                case 7: q.returnToStandby = !q.returnToStandby; break;
                case 8: q.led = !q.led; break;
                case 9:
                    if (!key.enter) return;
                    q.holdKey = {DefaultHoldKey};
                    q.toggleKey = {DefaultToggleKey};
                    q.g0Mode = G0Mode::Hold;
                    break;
            }
            break;
        case ControlPage::Hold:
        case ControlPage::Toggle: {
            const bool hold = control == ControlPage::Hold;
            if (controlIndex == 0) {
                auto& enabled = hold ? q.holdEnabled : q.toggleEnabled;
                enabled = !enabled;
            } else if (controlIndex == 1) {
                if (key.enter) {
                    assigning = hold ? CaptureMode::Hold : CaptureMode::Toggle;
                    assignmentArmed = false;
                    candidate = {};
                    show(Screen::Assign);
                }
                return;
            } else if (hold && controlIndex == 2) q.holdMs = cycle(q.holdMs, Thresholds, direction);
            else if (controlIndex == (hold ? 3 : 2)) adjustTime(hold ? q.holdLimit : q.toggleLimit, true);
            else {
                auto& quality = hold ? q.hold : q.toggle;
                quality = cycleQuality(quality, true, direction);
            }
            break;
        }
        case ControlPage::Hardware: {
            const bool hold = q.g0Mode == G0Mode::Hold;
            switch (controlIndex) {
                case 0: q.g0Mode = G0Mode((int(q.g0Mode) + direction + 4) % 4); break;
                case 1: p.captureWakes = !p.captureWakes; break;
                case 2: q.protection = !q.protection; break;
                case 3: case 5: case 10: case 11:
                    if (key.enter) {
                        hardwareReturn = controlIndex;
                        openControls(controlIndex == 3 ? ControlPage::QuickDisplay : controlIndex == 5 ?
                            ControlPage::ButtonTest : controlIndex == 10 ? ControlPage::SoundFeedback : ControlPage::Led);
                    }
                    return;
                case 4: q.returnToStandby = !q.returnToStandby; break;
                case 6: q.holdMs = cycle(q.holdMs, Thresholds, direction); break;
                case 7: q.debounceMs = cycle(q.debounceMs, Debounces, direction); break;
                case 8: case 9:
                    if (!hold && q.g0Mode != G0Mode::Toggle) { message = "Select Hold or Toggle"; return; }
                    if (controlIndex == 8) adjustTime(hold ? q.holdLimit : q.toggleLimit, true);
                    else {
                        auto& quality = hold ? q.hold : q.toggle;
                        quality = cycleQuality(quality, true, direction);
                    }
                    break;
                case 12: q.led = !q.led; break;
            }
            break;
        }
        case ControlPage::ButtonTest: return;
        case ControlPage::Quality:
            switch (controlIndex) {
                case 0: q.global = cycleQuality(q.global, false, direction); break;
                case 1: q.manual = cycleQuality(q.manual, true, direction); break;
                case 2: q.hold = cycleQuality(q.hold, true, direction); break;
                case 3: q.toggle = cycleQuality(q.toggle, true, direction); break;
                default: return;
            }
            break;
        case ControlPage::Duration:
            adjustTime(controlIndex == 0 ? q.holdLimit : q.toggleLimit, true);
            break;
        case ControlPage::Led:
            switch (controlIndex) {
                case 0:
                case 1:
                case 2:
                    if (key.enter) {
                        editingLed = LedEvent(controlIndex);
                        openControls(ControlPage::LedEvent);
                    }
                    return;
                case 3:
                    if (capabilities.rgbPin < 0 || capabilities.rgbSharesBacklight) {
                        message = "Standby RGB needs a separate supply";
                        return;
                    }
                    l.standby = !l.standby;
                    break;
                case 4: l.error = !l.error; break;
                case 5: l.ambientBrightness = constrain(int(l.ambientBrightness) + direction * 16, 0, 255); break;
                case 6: if (key.enter) openControls(ControlPage::FeedbackPreview); return;
                case 7: if (key.enter) openRgbStudio(true); return;
            }
            break;
        case ControlPage::SoundFeedback:
            switch (controlIndex) {
                case 7:
                    if (!key.enter) return;
                    if (usbAudio::computerAttached()) { message = "Disconnect computer first"; return; }
                    if (session || recovering || usb.active || phonePending || netJobActive || mmxActive()
                        || time.watch.state()==TimerState::Running || time.timer.state()==TimerState::Running) {
                        message = "Finish active job first"; return;
                    }
                    if (!usbSwitchArmed) {
                        usbSwitchArmed = true;
                        message = usbAudio::selected() ? "ENTER reboot to speaker" : "Unplug PC; ENTER reboot";
                        return;
                    }
                    usbSwitchArmed = false;
                    if ((menuWritePending || timeConfigDirty || volumeDirty) && !persist()) return;
                    usbAudio::stop();
                    usbAudio::switchRole();
                    return;
                case 9:
                    if (key.enter) message = usbAudio::diagnostics();
                    return;
                case 8:
                    if (key.enter) {
                        sound.cancel();
                        message = usbAudio::selected() && usbAudio::start(true) ? "440 Hz: left then right" : usbAudio::status();
                    }
                    return;
                case 0: soundSettings.start = !soundSettings.start; break;
                case 2: soundSettings.stop = !soundSettings.stop; break;
                case 1:
                case 3:
                    if (key.enter) {
                        editingSound = controlIndex == 1 ? FeedbackCue::Start : FeedbackCue::Stop;
                        const auto selected = editingSound == FeedbackCue::Start ? soundSettings.startProfile : soundSettings.stopProfile;
                        openControls(ControlPage::SoundProfiles);
                        controlIndex = int(selected);
                    }
                    return;
                case 4: soundSettings.volume = constrain(int(soundSettings.volume) + direction * 13, 0, 255); break;
                case 5:
                case 6:
                    if (key.enter) {
                        const bool start = controlIndex == 5;
                        sound.feedback(start ? soundSettings.startProfile : soundSettings.stopProfile,
                            start ? FeedbackCue::Start : FeedbackCue::Stop, soundSettings.volume);
                        message = "Sound preview";
                    }
                    return;
            }
            break;
        case ControlPage::SoundProfiles:
            if (!key.enter) return;
            if (editingSound == FeedbackCue::Start) soundSettings.startProfile = SoundProfile(controlIndex);
            else soundSettings.stopProfile = SoundProfile(controlIndex);
            sound.cancel();
            openControls(ControlPage::SoundFeedback);
            controlIndex = editingSound == FeedbackCue::Start ? 1 : 3;
            break;
        case ControlPage::LedEvent: {
            auto& e = l.event(editingLed);
            switch (controlIndex) {
                case 0: e.enabled = !e.enabled; break;
                case 1: e.palette = (int(e.palette) + direction + 8) % 8; break;
                case 2: e.brightness = constrain(int(e.brightness) + direction * 16, 0, 255); break;
                case 3: e.pattern = LedPattern((int(e.pattern) + direction + 10) % 10); break;
                case 4:
                    if (!usesDuration(editingLed, e.pattern)) return;
                    adjustMilliseconds(e.durationMs, 100, MaxFeedbackMs, EventDurations, 7);
                    break;
                case 5: if (usesInterval(e.pattern)) adjustMilliseconds(e.intervalMs, 40, 5000, Intervals, 9); else return; break;
                case 6: if (usesCount(editingLed, e.pattern)) e.flashes = constrain(int(e.flashes) + direction, 1, 20); else return; break;
                case 7:
                    if (key.enter) {
                        edit(Edit::Rgb);
                        snprintf(entry, sizeof(entry), "%06lX", (unsigned long)e.custom);
                    }
                    return;
                case 8: if (key.enter) previewLed(editingLed); return;
            }
            break;
        }
        case ControlPage::MenuLayout:
            switch (controlIndex) {
                case 0: layoutDraft.carousel = !layoutDraft.carousel; break;
                case 1: if (key.enter) openControls(ControlPage::Carousel); break;
                case 2: layoutDraft.remember = !layoutDraft.remember; break;
                case 3:
                    if (key.enter) { previewTile = tile; show(Screen::MenuPreview); }
                    break;
                case 4:
                    if (key.enter) { confirmation = Confirm::LayoutDefaults; show(Screen::Confirm); }
                    break;
            }
            return;
        case ControlPage::Carousel: {
            auto& m = layoutDraft;
            switch (controlIndex) {
                case 0: m.animate = !m.animate; break;
                case 1: m.speed = cycle(m.speed, MenuSpeeds, direction); break;
                case 2: m.center = cycle(m.center, CenterSizes, direction); break;
                case 3:
                    if (m.center == 64) m.side = cycle(m.side, SideSizes, direction);
                    else if (m.center == 60) m.side = m.side == 42 ? 44 : 42;
                    break;
                case 4: m.loop = !m.loop; break;
                case 5: m.labels = !m.labels; break;
                case 6: m.indicator = !m.indicator; break;
            }
            m.validate();
            return;
        }
        case ControlPage::Backlight:
            switch (controlIndex) {
                case LayoutRow:
                    if (key.enter) { layoutDraft = settings.menuLayout; openControls(ControlPage::MenuLayout); }
                    return;
                case 0: openBrightness(key.enter ? 0 : direction); return;
                case 2: d.standbyBrightness = constrain(int(d.standbyBrightness) + direction * 13, 0, 255); break;
                case 3: p.autoDim = !p.autoDim; break;
                case 4: adjustTime(p.dimSeconds, false); break;
                case 5: adjustTime(p.offSeconds, false); break;
                case 6: adjustTime(d.recordSeconds, false); break;
                case 7: p.anyKeyWakes = !p.anyKeyWakes; break;
                case 8: d.wakeOnCapture = !d.wakeOnCapture; break;
                case 9: d.keepManualOn = !d.keepManualOn; break;
                case 10: adjustMilliseconds(d.savedMs, 0, MaxFeedbackMs, SavedDurations, 6); break;
                case 11: d.fade = !d.fade; break;
                case 12:
                    if (key.enter) {
                        displayPreview = true;
                        displayPreviewAt = millis();
                        message = "Display preview in progress";
                    }
                    return;
            }
            break;
        case ControlPage::QuickDisplay:
            switch (controlIndex) {
                case 0: d.hold = DisplayMode((int(d.hold) + direction + 4) % 4); break;
                case 1: d.toggle = DisplayMode((int(d.toggle) + direction + 4) % 4); break;
                case 2: adjustTime(d.quickSeconds, false); break;
                case 3: d.waveform = !d.waveform; break;
                case 4: d.animation = !d.animation; break;
                case 5: adjustMilliseconds(d.savedMs, 0, MaxFeedbackMs, SavedDurations, 6); break;
                case 6: q.returnToStandby = !q.returnToStandby; break;
            }
            break;
        case ControlPage::Device:
            switch (controlIndex) {
                case 0: if (key.enter) edit(Edit::Device); return;
                case 1:
                    settings.volume = constrain(int(settings.volume) + direction * 16, 0, 255);
                    M5Cardputer.Speaker.setVolume(settings.volume);
                    break;
                case 2: settings.startupSound = !settings.startupSound; break;
                case 3: settings.uiSound = !settings.uiSound; if (!settings.uiSound) sound.cancel(); break;
                case 4: settings.animation = !settings.animation; break;
                case 5: if (key.enter) openControls(ControlPage::FeedbackPreview); return;
                case 6:
                    if (key.enter) { confirmation = Confirm::Defaults; show(Screen::Confirm); }
                    return;
            }
            break;
        case ControlPage::RgbStudio:
        case ControlPage::Dashboard:
        case ControlPage::Network:
        case ControlPage::Time:
        case ControlPage::Storage: return;
        case ControlPage::FeedbackPreview:
            if (!key.enter) return;
            if (controlIndex <= 1) {
                const bool start = controlIndex == 0;
                sound.feedback(start ? soundSettings.startProfile : soundSettings.stopProfile,
                    start ? FeedbackCue::Start : FeedbackCue::Stop, soundSettings.volume);
                message = "Sound preview";
            } else if (controlIndex <= 4) {
                previewLed(LedEvent(controlIndex - 2));
            } else if (controlIndex == 5) {
                displayPreview = true;
                displayPreviewAt = millis();
                message = "Display preview in progress";
            } else {
                sound.cancel();
                confirmation = Confirm::FeedbackDefaults;
                show(Screen::Confirm);
            }
            return;
    }
    if (screen == Screen::Controls && !persist()) {
        q = previousCapture;
        p.captureWakes = previousWake;
    }
}

void App::handleAssignment(const Key& key) {
    if (key.back && (key.physical.fresh & keyBit(DelKey))) { show(Screen::Controls); return; }
    if (g0.down) {
        if (g0.pressed && assignmentArmed && !key.physical.pressed()) {
            auto draft = settings.capture;
            const bool valid = draft.assign(assigning, Hotkey(BtnG0));
            candidate = valid ? Hotkey(BtnG0) : Hotkey();
            message = valid ? "Release BtnG0 then ENTER" : "Change BtnG0 mode in Hardware";
            dirty = true;
        }
        return;
    }
    if (!key.physical.pressed()) { assignmentArmed = true; return; }
    if (!assignmentArmed || !key.physical.fresh) return;
    if (key.enter) {
        const auto previous = settings.capture;
        if (candidate.id == NoKey) {
            message = "ENTER is reserved";
            dirty = true;
        } else if (key.physical.held == keyBit(EnterKey) && settings.capture.assign(assigning, candidate)) {
            if (persist()) show(Screen::Controls);
            else { settings.capture = previous; dirty = true; }
        }
        return;
    }
    const auto held = key.physical.held;
    const bool chord = key.physical.down(FnKey) && held != keyBit(FnKey);
    const auto candidateBits = chord ? held & ~keyBit(FnKey) : held;
    if (!candidateBits || (candidateBits & (candidateBits - 1))) return;
    for (uint8_t id = 0; id < 56; ++id) {
        if (!(candidateBits & keyBit(id)) || !assignableKey(id)) continue;
        const auto other = assigning == CaptureMode::Hold ? settings.capture.toggleKey : settings.capture.holdKey;
        if (!hotkeysCompatible({id, chord}, other)) {
            candidate = {};
            const auto otherMode = assigning == CaptureMode::Hold ? CaptureMode::Toggle : CaptureMode::Hold;
            if (settings.capture.binding(otherMode).id == BtnG0) message = "Key reserved as keyboard fallback";
            else message = id == other.id ? "That key is already assigned" : "FN conflicts with the other chord";
        } else {
            candidate = {id, chord};
            message = shortcutConflict(candidate) ? "Capture takes shortcut priority" : nullptr;
        }
        dirty = true;
        return;
    }
}

void App::handleStorage(const Key& key) {
    constexpr int Rows = 11;
    if (key.back) { if (!recovering) show(Screen::Settings); return; }
    if (key.y) storageIndex = (storageIndex + key.y + Rows) % Rows;
    if (!key.enter || recovering) return;
    PowerManager::Lease lease(power, PowerOwner::Storage);
    const bool wasReady = storage.ready();
    switch (storageIndex) {
        case 6:
            snprintf(storageResult, sizeof(storageResult), "%s", storage.probe() ? "Write/read/delete passed" : "Write test needs attention");
            break;
        case 7:
            snprintf(storageResult, sizeof(storageResult), "%s", storage.remount() ? "SD ready" : "Remount needs attention");
            break;
        case 8:
            if (storage.ready()) startRecovery(true);
            else snprintf(storageResult, sizeof(storageResult), "Repair and test SD first");
            return;
        case 9:
            snprintf(storageResult, sizeof(storageResult), "%s", storage.repair() ? "Directories and SD ready" : "Repair needs attention");
            break;
        case 10:
            if (storage.lastIssue() != SdIssue::None) storageNotice(Screen::Storage);
            return;
        default: return;
    }
    if (!wasReady && storage.ready()) {
        loadSettings();
        apply();
        startRecovery();
    }
    space = storage.space();
}

void App::drawStorage() {
    ControlRow rows[11];
    const char* const names[] = {"Card status", "Filesystem", "Directory check", "Total capacity", "Available capacity", "Used capacity",
        "Write test", "Remount SD", "Run Recovery", "Repair directories", "Last storage error"};
    for (unsigned i = 0; i < sizeof(names) / sizeof(*names); ++i) rows[i].label = names[i];
    const auto issue = storage.lastIssue();
    copyValue(rows[0].value, storage.ready() ? "SD READY" : storage.cardMounted() ? "Mounted" : issue == SdIssue::NoCard ? "Missing" : "Mount failed");
    copyValue(rows[1].value, storage.filesystem());
    copyValue(rows[2].value, storage.directoriesReady() ? "PASS" : storage.cardMounted() ? "CHECK" : "--");
    for (int i = 3; i <= 5; ++i) {
        const auto bytes = i == 3 ? space.capacity : i == 4 ? space.free : space.capacity - space.free;
        if (space.capacity) snprintf(rows[i].value, sizeof(rows[i].value), "%.2f GB", bytes / 1e9);
        else copyValue(rows[i].value, "--");
    }
    copyValue(rows[6].value, storage.writeTestPassed() ? "PASS  >" : "TEST  >");
    for (int i = 7; i <= 9; ++i) copyValue(rows[i].value, ">");
    if (issue == SdIssue::None) copyValue(rows[10].value, "None");
    else snprintf(rows[10].value, sizeof(rows[10].value), "SD-%03u  >", unsigned(issue));
    ui.controls(ControlPage::Storage, rows, 11, storageIndex,
        recovering ? "Scanning recovery files..." : storageResult[0] ? storageResult : "ENTER Run", "STORAGE DIAGNOSTICS");
}

void App::previewLed(LedEvent event) {
    if (capabilities.rgbPin < 0) { message = "RGB unavailable for this board"; return; }
    auto selected = settings.led.event(event);
    selected.enabled = true;
    if (!visibleEvent(selected)) { message = "Choose a visible LED pattern"; return; }
    editingLed = event;
    ledTesting = true;
    ledTestAt = millis();
    ledTestMs = selected.durationMs;
    led.preview(event, ledTestAt);
    message = "Playing configured RGB pattern";
}

void App::drawControls() {
    int count = 0;
    const auto names = labels(control, count);
    ControlRow rows[14];
    if (!names || count <= 0 || count > int(sizeof(rows) / sizeof(*rows))) { show(Screen::Settings); return; }
    controlIndex = std::max(0, std::min(controlIndex, count - 1));
    for (int i = 0; i < count; ++i) rows[i].label = names[i];
    const auto& p = settings.power;
    const auto& q = settings.capture;
    const auto& l = settings.led;
    const auto& d = settings.display;
    const auto& soundSettings = settings.recordingSound;
    const char* title = nullptr;
    const bool standaloneLed = capabilities.rgbPin >= 0 && !capabilities.rgbSharesBacklight;
    const char* tip = "ARROWS Change   ENTER Open";
    switch (control) {
        case ControlPage::Power:
            copyValue(rows[0].value, powerName(p.profile));
            boolText(rows[1].value, p.autoStandby);
            timeoutText(rows[2].value, p.dimSeconds);
            timeoutText(rows[3].value, p.offSeconds);
            timeoutText(rows[4].value, p.standbySeconds);
            copyValue(rows[5].value, p.anyKeyWakes ? "Any key" : "Enter");
            boolText(rows[6].value, p.captureWakes);
            boolText(rows[7].value, p.returnToStandby);
            boolText(rows[8].value, p.idleClock);
            boolText(rows[9].value, p.lowBattery);
            copyValue(rows[10].value, standaloneLed ? (l.standby ? "ON" : "OFF") : "LCD coupled");
            copyValue(rows[11].value, "Power Save");
            copyValue(rows[12].value, capabilities.lightSleep || capabilities.deepSleep ? "See board" : "Pending test");
            copyValue(rows[BatteryMenuRow].value, ">");
            if (controlIndex >= 2 && controlIndex <= 4) tip = "ENTER Custom seconds";
            break;
        case ControlPage::BatteryMonitor: {
            const auto& options = settings.battery;
            boolText(rows[0].value, options.percentage);
            boolText(rows[1].value, options.indicator);
            boolText(rows[2].value, options.animation);
            boolText(rows[3].value, options.voltage);
            boolText(rows[4].value, options.warning);
            boolText(rows[5].value, options.estimate);
            copyValue(rows[6].value, ">");
            if (controlIndex == 5) tip = "Voltage trend experiment";
            break;
        }
        case ControlPage::BatteryDiagnostics: {
            const auto& reading = battery.status();
            if (reading.percentage >= 0) snprintf(rows[0].value, sizeof(rows[0].value), "%d%% est.", reading.percentage);
            else copyValue(rows[0].value, "--");
            if (reading.rawMv >= 0) snprintf(rows[1].value, sizeof(rows[1].value), "%d mV", reading.rawMv);
            else copyValue(rows[1].value, "--");
            if (reading.filteredMv >= 0) snprintf(rows[2].value, sizeof(rows[2].value), "%d mV", reading.filteredMv);
            else copyValue(rows[2].value, "--");
            copyValue(rows[3].value, externalPowerName(reading.external));
            copyValue(rows[4].value, batteryChargeName(reading));
            copyValue(rows[5].value, batteryStateName(reading.state));
            copyValue(rows[6].value, batteryMethod(reading, batteryHardware));
            copyValue(rows[7].value, batteryConfidence(reading));
            copyValue(rows[8].value, batteryHardware.chargeStatus ? "Available" : "Unavailable");
            if (reading.measured) {
                snprintf(rows[9].value, sizeof(rows[9].value), "%lu s ago",
                    (unsigned long)((millis() - reading.lastValidMs) / 1000));
            } else copyValue(rows[9].value, "Never");
            copyValue(rows[10].value, powerName(p.profile));
            copyValue(rows[11].value, "ENTER");
            tip = "Voltage-based estimate";
            break;
        }
        case ControlPage::Quick:
            boolText(rows[0].value, q.enabled);
            keyText(rows[1].value, q.binding(CaptureMode::Hold));
            keyText(rows[2].value, q.binding(CaptureMode::Toggle));
            copyValue(rows[3].value, G0Names[int(q.g0Mode)]);
            millisecondsText(rows[4].value, q.debounceMs);
            copyValue(rows[5].value, ">");
            copyValue(rows[6].value, ">");
            boolText(rows[7].value, q.returnToStandby);
            boolText(rows[8].value, q.led);
            copyValue(rows[9].value, "BtnG0 / T");
            break;
        case ControlPage::Hold:
        case ControlPage::Toggle: {
            const bool hold = control == ControlPage::Hold;
            const auto mode = hold ? CaptureMode::Hold : CaptureMode::Toggle;
            boolText(rows[0].value, hold ? q.holdEnabled : q.toggleEnabled);
            keyText(rows[1].value, q.binding(mode));
            if (hold) millisecondsText(rows[2].value, q.holdMs);
            timeoutText(rows[hold ? 3 : 2].value, q.limit(mode), "Unlimited");
            copyValue(rows[hold ? 4 : 3].value, qualityName(hold ? q.hold : q.toggle));
            if (hold && controlIndex == 2 && q.threshold(mode) > q.holdMs) tip = "Protection minimum 150 ms";
            break;
        }
        case ControlPage::Hardware: {
            const bool hold = q.g0Mode == G0Mode::Hold;
            const bool assigned = hold || q.g0Mode == G0Mode::Toggle;
            copyValue(rows[0].value, G0Names[int(q.g0Mode)]);
            boolText(rows[1].value, p.captureWakes);
            boolText(rows[2].value, q.protection);
            copyValue(rows[3].value, ">");
            copyValue(rows[4].value, (q.returnToStandby || p.returnToStandby) ? "Standby" : "Previous");
            copyValue(rows[5].value, "TEST");
            millisecondsText(rows[6].value, q.holdMs);
            millisecondsText(rows[7].value, q.debounceMs);
            if (assigned) {
                timeoutText(rows[8].value, hold ? q.holdLimit : q.toggleLimit, "Unlimited");
                copyValue(rows[9].value, qualityName(hold ? q.hold : q.toggle));
            } else for (int i=8; i<=9; ++i) copyValue(rows[i].value, "--");
            copyValue(rows[10].value, ">");
            copyValue(rows[11].value, ">");
            boolText(rows[12].value, q.led);
            if (!capabilities.btnG0) tip = "BtnG0 unavailable";
            else if (controlIndex == 2) tip = q.protection ? "Hold >=150  Toggle >=80 ms" : "Configured timing only";
            else if (controlIndex == 6 && hold && q.threshold(CaptureMode::Hold) > q.holdMs)
                tip = "Protection minimum 150 ms";
            else if (controlIndex == 4 && p.returnToStandby) tip = "Power forces standby";
            else if (assigned && (!q.enabled || !(hold ? q.holdEnabled : q.toggleEnabled))) tip = "Capture mode is off";
            break;
        }
        case ControlPage::ButtonTest: {
            copyValue(rows[0].value, !capabilities.btnG0 ? "N/A" : g0.down ? "DOWN" : "UP");
            copyValue(rows[1].value, g0.armed ? "ARMED" : "WAIT");
            copyValue(rows[2].value, g0.stable ? "PRESSED" : "RELEASED");
            snprintf(rows[3].value, sizeof(rows[3].value), "%lu", (unsigned long)g0.presses);
            snprintf(rows[4].value, sizeof(rows[4].value), "%lu", (unsigned long)g0.releases);
            snprintf(rows[5].value, sizeof(rows[5].value), "%lu ms",
                (unsigned long)(g0.stable ? millis() - g0.pressedAt : g0.lastHold));
            if (g0FirstBlockMs) millisecondsText(rows[6].value, g0FirstBlockMs);
            else copyValue(rows[6].value, "--");
            tip = "Test only / capture off";
            break;
        }
        case ControlPage::Quality: {
            copyValue(rows[0].value, qualityName(q.global));
            copyValue(rows[1].value, qualityName(q.manual));
            copyValue(rows[2].value, qualityName(q.hold));
            copyValue(rows[3].value, qualityName(q.toggle));
            const auto effective = controlIndex == 1 ? q.quality(CaptureMode::Manual)
                : controlIndex == 2 ? q.quality(CaptureMode::Hold)
                : controlIndex == 3 ? q.quality(CaptureMode::Toggle) : q.global;
            const auto rate = sampleRate(effective);
            snprintf(rows[4].value, sizeof(rows[4].value), "%lu kHz / 16-bit", (unsigned long)(rate / 1000));
            snprintf(rows[5].value, sizeof(rows[5].value), "%.2f MB", rate * 120 / 1000000.0);
            const uint64_t usable = space.free > 96 * 1024 ? space.free - 96 * 1024 : 0;
            const auto seconds = std::min<uint64_t>(usable, MaxPcmBytes) / (rate * 2);
            snprintf(rows[6].value, sizeof(rows[6].value), "%llu h %02llu m", seconds / 3600, seconds / 60 % 60);
            snprintf(rows[7].value, sizeof(rows[7].value), "%.2f MB", space.free / 1000000.0);
            tip = "PCM WAV / Mono";
            break;
        }
        case ControlPage::Duration:
            timeoutText(rows[0].value, q.holdLimit, "Unlimited");
            timeoutText(rows[1].value, q.toggleLimit, "Unlimited");
            tip = "ARROWS Preset   ENTER Custom";
            break;
        case ControlPage::Led:
            boolText(rows[0].value, l.start.enabled);
            boolText(rows[1].value, l.active.enabled);
            boolText(rows[2].value, l.saved.enabled);
            copyValue(rows[3].value, standaloneLed ? (l.standby ? "ON" : "OFF") : "LCD coupled");
            boolText(rows[4].value, l.error);
            snprintf(rows[5].value, sizeof(rows[5].value), "%u%%", (unsigned(l.ambientBrightness) * 100 + 127) / 255);
            rows[5].meter = l.ambientBrightness;
            copyValue(rows[6].value, ">");
            copyValue(rows[7].value, ">");
            break;
        case ControlPage::SoundFeedback:
            boolText(rows[0].value, soundSettings.start);
            copyValue(rows[1].value, soundProfileName(soundSettings.startProfile));
            boolText(rows[2].value, soundSettings.stop);
            copyValue(rows[3].value, soundProfileName(soundSettings.stopProfile));
            snprintf(rows[4].value, sizeof(rows[4].value), "%u%%", (unsigned(soundSettings.volume) * 100 + 127) / 255);
            rows[4].meter = soundSettings.volume;
            copyValue(rows[5].value, "> PLAY");
            copyValue(rows[6].value, "> PLAY");
            if (count > 7) {
                copyValue(rows[7].value, usbAudio::selected() ? "USB headphones" : "Speaker / device");
                copyValue(rows[8].value, usbAudio::selected() ? usbAudio::status() : "Select USB first");
                copyValue(rows[9].value, "ENTER to cycle");
            }
            break;
        case ControlPage::SoundProfiles:
            title = editingSound == FeedbackCue::Start ? "START SOUND PROFILES" : "STOP SOUND PROFILES";
            for (int i = 0; i < count; ++i)
                millisecondsText(rows[i].value, feedbackDuration(SoundProfile(i), editingSound));
            tip = "P Preview  ENTER Select";
            break;
        case ControlPage::LedEvent: {
            const auto& e = l.event(editingLed);
            title = ledEventName(editingLed);
            boolText(rows[0].value, e.enabled);
            copyValue(rows[1].value, ledColorName(e.palette));
            rows[1].swatch = ledColor(e);
            snprintf(rows[2].value, sizeof(rows[2].value), "%u%%", unsigned(e.brightness) * 100 / 255);
            rows[2].meter = e.brightness;
            copyValue(rows[3].value, ledPatternName(e.pattern));
            if (usesDuration(editingLed, e.pattern)) millisecondsText(rows[4].value, e.durationMs);
            else copyValue(rows[4].value, "Session");
            if (usesInterval(e.pattern)) millisecondsText(rows[5].value, e.intervalMs);
            else copyValue(rows[5].value, "--");
            if (usesCount(editingLed, e.pattern)) snprintf(rows[6].value, sizeof(rows[6].value), "%u", e.flashes);
            else copyValue(rows[6].value, "--");
            snprintf(rows[7].value, sizeof(rows[7].value), "#%06lX", (unsigned long)e.custom);
            copyValue(rows[8].value, "ENTER");
            if (capabilities.rgbSharesBacklight && controlIndex == 8) tip = "RGB uses full LCD brightness";
            break;
        }
        case ControlPage::MenuLayout:
            copyValue(rows[0].value, layoutDraft.carousel ? "CAROUSEL 1x3" : "GRID 3x2");
            copyValue(rows[1].value, ">");
            boolText(rows[2].value, layoutDraft.remember);
            copyValue(rows[3].value, "> VIEW");
            copyValue(rows[4].value, "> RESET");
            tip = "TAB Save   ENTER Edit";
            break;
        case ControlPage::Carousel: {
            const auto& m = layoutDraft;
            boolText(rows[0].value, m.animate);
            snprintf(rows[1].value, sizeof(rows[1].value), "%s %u ms",
                m.speed == 100 ? "Fast" : m.speed == 180 ? "Normal" : "Smooth", unsigned(m.speed));
            snprintf(rows[2].value, sizeof(rows[2].value), "%u px", unsigned(m.center));
            snprintf(rows[3].value, sizeof(rows[3].value), "%u px", unsigned(m.side));
            boolText(rows[4].value, m.loop);
            boolText(rows[5].value, m.labels);
            boolText(rows[6].value, m.indicator);
            tip = controlIndex == 3 && m.center < 64 ? "Larger sides need 64 px" : "ARROWS Change";
            break;
        }
        case ControlPage::Backlight:
            snprintf(rows[0].value, sizeof(rows[0].value), "%u%%", (unsigned(settings.brightness) * 100 + 127) / 255);
            snprintf(rows[2].value, sizeof(rows[2].value), "%u%%", unsigned(d.standbyBrightness) * 100 / 255);
            rows[0].meter = settings.brightness;
            rows[2].meter = d.standbyBrightness;
            boolText(rows[3].value, p.autoDim);
            timeoutText(rows[4].value, p.dimSeconds);
            timeoutText(rows[5].value, p.offSeconds, "Always On");
            timeoutText(rows[6].value, d.recordSeconds, "Always On");
            copyValue(rows[7].value, p.anyKeyWakes ? "Any key" : "Enter");
            boolText(rows[8].value, d.wakeOnCapture);
            boolText(rows[9].value, d.keepManualOn);
            millisecondsText(rows[10].value, d.savedMs);
            boolText(rows[11].value, d.fade);
            copyValue(rows[12].value, "> TEST");
            copyValue(rows[LayoutRow].value, settings.menuLayout.carousel ? "Carousel >" : "Grid >");
            break;
        case ControlPage::QuickDisplay:
            copyValue(rows[0].value, displayModeName(d.hold));
            copyValue(rows[1].value, displayModeName(d.toggle));
            timeoutText(rows[2].value, d.quickSeconds, "Always On");
            boolText(rows[3].value, d.waveform);
            boolText(rows[4].value, d.animation);
            millisecondsText(rows[5].value, d.savedMs);
            boolText(rows[6].value, q.returnToStandby);
            if (capabilities.rgbSharesBacklight && (controlIndex == 0 || controlIndex == 1))
                tip = "LCD fallback when RGB shares power";
            break;
        case ControlPage::Device:
            snprintf(rows[0].value, sizeof(rows[0].value), "%.18s", settings.name);
            snprintf(rows[1].value, sizeof(rows[1].value), "%u%%", unsigned(settings.volume) * 100 / 255);
            boolText(rows[2].value, settings.startupSound);
            boolText(rows[3].value, settings.uiSound);
            boolText(rows[4].value, settings.animation);
            copyValue(rows[5].value, ">");
            copyValue(rows[6].value, ">");
            break;
        case ControlPage::RgbStudio:
        case ControlPage::Dashboard:
        case ControlPage::Network:
        case ControlPage::Time:
        case ControlPage::Storage: return;
        case ControlPage::FeedbackPreview:
            for (int i = 0; i < count; ++i) copyValue(rows[i].value, "ENTER");
            break;
    }
    ui.controls(control, rows, count, controlIndex, message ? message : tip, title);
}

}
