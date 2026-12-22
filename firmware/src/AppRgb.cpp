#include "App.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace mnx {
namespace {
constexpr const char* Home[] = {"Animation library", "Custom sequences", "Event animations", "Ambient mode", "Diagnostics", "Save changes", "Restore defaults", "Cancel"};
constexpr const char* Animation[] = {"Enabled", "Brightness", "Color step (ms)", "Transition", "Transition (ms)", "Direction", "Cycles", "Loop gap (ms)",
    "Max runtime (sec)", "End behavior", "Gamma", "Base color", "Sequence slot", "Preview / Test"};
constexpr const char* Mapping[] = {"Enabled", "Profile", "Brightness", "Color step (ms)", "Cycles", "Max runtime (ms)", "Preview mapping"};
constexpr const char* Ambient[] = {"Clock Dashboard", "Profile", "Brightness", "Color step (ms)", "Max runtime (sec)", "Stop on activity",
    "Resume after events", "Start ambient now", "Stop ambient"};
constexpr const char* Diagnostics[] = {"Board", "RGB data GPIO", "Power source", "LED owner", "Current RGB", "Free heap", "Largest allocation",
    "Preview LCD boost", "Event LCD boost", "Test selected profile"};
constexpr const char* Color[] = {"Palette", "Custom hex", "Preview color", "Use color", "Delete color"};
constexpr const char* Transitions[] = {"Instant", "Linear Fade", "Smooth Fade", "Breathing"};
constexpr const char* Directions[] = {"Forward", "Reverse", "Ping-Pong"};
constexpr const char* Ends[] = {"Restore indicator", "LED Off", "Hold final color"};

template <unsigned N> constexpr int count(const char* const (&)[N]) { return N; }
int cycle(int row, int direction, int size) { return (row + direction + size) % size; }
void word(ControlRow& row, const char* label) { snprintf(row.value, sizeof(row.value), "%s", label); }
void num(ControlRow& row, unsigned value) { snprintf(row.value, sizeof(row.value), "%u", value); }
void flag(ControlRow& row, bool on) { word(row, on ? "ON" : "OFF"); }
void percent(ControlRow& row, unsigned brightness) { snprintf(row.value, sizeof(row.value), "%u%%", brightness); }
void swatch(ControlRow& row, uint32_t color) { row.swatch = color; snprintf(row.value, sizeof(row.value), "%06lX", (unsigned long)color); }

int available(RgbEvent (&events)[unsigned(RgbEvent::Count)], bool charge) {
    int used = 0;
    for (unsigned i = 0; i < unsigned(RgbEvent::Count); ++i) {
        const auto event = RgbEvent(i);
        if (charge || (event != RgbEvent::ChargeStart && event != RgbEvent::ChargeFull)) events[used++] = event;
    }
    return used;
}
RgbOwner eventOwner(RgbEvent event) {
    switch (event) {
        case RgbEvent::RecordPrepare: case RgbEvent::RecordSaved: return RgbOwner::RecordEvent;
        case RgbEvent::Timer: case RgbEvent::Alarm: return RgbOwner::Alert;
        case RgbEvent::ChargeStart: case RgbEvent::ChargeFull: case RgbEvent::NetworkUp: case RgbEvent::NetworkDown: return RgbOwner::LinkCharge;
        case RgbEvent::WatchStart: case RgbEvent::WatchStop: return RgbOwner::Stopwatch;
        default: return RgbOwner::BootWake;
    }
}
RgbParams configuredEvent(const RgbStudioSettings& studio, RgbEvent event) {
    const auto& map = studio.events[unsigned(event)];
    auto params = studio.profiles[unsigned(map.profile)];
    params.stepMs = map.stepMs;
    params.cycles = map.cycles;
    params.brightness = map.brightness;
    params.maxMs = std::min(params.maxMs, uint32_t(map.maxMs));
    if (event == RgbEvent::Wake || event == RgbEvent::Startup) params.maxMs = std::min(params.maxMs, 3000u);
    // Transient events release the pixel when their validity window is over.
    return params;
}
RgbSequence colors(const RgbStudioSettings& studio, RgbProfile id, const RgbParams& params) {
    return rgbProfileColors(id, params.rgb, studio.sequences[params.sequence]);
}
}

bool App::rgbLowBattery() const {
    const auto& reading = battery.status();
    return reading.critical || reading.state == BatteryState::LowBattery || reading.state == BatteryState::CriticalBattery;
}

bool App::emitRgb(RgbEvent event, uint32_t now, const LedEventSettings* legacy) {
    const auto& studio = settings.rgbStudio;
    const auto& map = studio.events[unsigned(event)];
    if (!map.enabled || capabilities.rgbPin < 0 || battery.status().critical) return false;
    const auto owner = eventOwner(event);
    if (session && owner != RgbOwner::RecordEvent) return false;
    if (rgbLowBattery() && owner < RgbOwner::Alert) return false;
    if (power.dark() && (capabilities.rgbSharesBacklight || (event != RgbEvent::PowerSave && owner != RgbOwner::Alert))) return false;
    auto params = configuredEvent(studio, event);
    if (legacy) {
        if (!visibleEvent(*legacy)) return false;
        params.brightness = std::min<unsigned>(params.brightness, unsigned(legacy->brightness) * 100 / 255);
        params.maxMs = std::min(params.maxMs, legacy->durationMs);
    }
    if (!led.animate(owner, params, colors(studio, map.profile, params), now, legacy != nullptr)) return false;
    if (owner == RgbOwner::BootWake) rgbBootEvent = event;
    return true;
}

bool App::startAmbient(const RgbStudioSettings& studio, uint32_t now) {
    if (session || recovering || power.dark() || rgbLowBattery() || capabilities.rgbPin < 0) return false;
    const auto& ambient = studio.ambient;
    auto p = studio.profiles[unsigned(ambient.profile)];
    p.brightness = ambient.brightness;
    p.stepMs = ambient.stepMs;
    p.maxMs = std::min(ambient.maxMs, p.maxMs);
    if (!led.decorate(RgbOwner::Ambient, p, colors(studio, ambient.profile, p), now, ambient.resume)) return false;
    ambientStopsOnKey = ambient.stopOnActivity;
    ambientActive = true;
    return true;
}

void App::stopAmbient() {
    if (ambientActive && led.decorationSource() == RgbOwner::Ambient) led.cancelDecoration();
    ambientActive = false;
}

void App::updateRgb(uint32_t now) {
    led.critical(battery.status().critical, now);
    const auto state = power.state();
    if (state != previousRgbPower) {
        if (state == PowerState::Standby) emitRgb(RgbEvent::PowerSave, now);
        else if (previousRgbPower == PowerState::Standby && rgbBootEvent == RgbEvent::PowerSave)
            led.cancelAnimation(RgbOwner::BootWake);
        previousRgbPower = state;
    }
    if (screen != Screen::Dashboard) ambientAttempted = false;
    if (session || recovering || power.dark() || rgbLowBattery()) {
        stopAmbient();
        rgbPreview.stop();
        led.cancelAnimation(RgbOwner::LinkCharge);
        if (session || recovering || rgbLowBattery() || state != PowerState::Standby || capabilities.rgbSharesBacklight)
            led.cancelAnimation(RgbOwner::BootWake);
        if (led.decorationSource() == RgbOwner::Preview) led.cancelDecoration();
        return;
    }
    if (!led.decorationFrame(now).active) ambientActive = false;
    if (screen == Screen::Dashboard && !ambientAttempted && !alertOverlay && settings.rgbStudio.ambient.dashboard) {
        ambientAttempted = true;
        if (!ambientActive) startAmbient(settings.rgbStudio, now);
    }
}

bool App::rgbEditing() const {
    return screen == Screen::Rgb && rgbPage != RgbPage::Home && rgbPage != RgbPage::Library
        && rgbPage != RgbPage::Preview && rgbPage != RgbPage::Diagnostics;
}

void App::openRgbStudio(bool fromLed) {
    rgbDraft = settings.rgbStudio;
    rgbFromLed = fromLed;
    openRgbPage(RgbPage::Home);
}

void App::openRgbPage(RgbPage page, int row) {
    if (rgbPage == RgbPage::Preview && page != RgbPage::Preview) {
        rgbPreview.stop();
        if (led.decorationSource() == RgbOwner::Preview) led.cancelDecoration();
    }
    rgbPage = page;
    rgbRow = row;
    show(Screen::Rgb);
}

void App::startRgbPreview(const char* label, const RgbParams& params, const RgbSequence& seq) {
    const auto now = millis();
    if (rgbLowBattery() || session || recovering || power.dark()) { message = "Preview unavailable now"; return; }
    if (!rgbPreview.start(params, seq, now, true)) { message = "Enable animation first"; return; }
    stopAmbient();
    led.decorate(RgbOwner::Preview, params, seq, now, false);
    rgbPreviewTitle = label;
    rgbPreviewParams = params;
    rgbPreviewColors = seq;
    if (rgbPage != RgbPage::Preview) { rgbPreviewReturn = rgbPage; rgbPreviewRow = rgbRow; }
    openRgbPage(RgbPage::Preview);
}

void App::handleRgb(const Key& key) {
    auto& p = rgbDraft.profiles[unsigned(rgbProfile)];
    auto& sequence = rgbDraft.sequences[rgbSequenceIndex];
    const auto select = key.enter || key.x;
    const int direction = key.x ? key.x : 1;
    const auto range = [&](int value, int lo, int hi, int step = 1) {
        return constrain(value + direction * step * (key.physical.down(ShiftKey) ? 5 : 1), lo, hi);
    };
    const auto scroll = [&](int size) {
        if (key.y) { rgbRow = cycle(std::min(rgbRow, size - 1), key.y, size); message = nullptr; }
    };
    const auto leave = [&]() {
        if (rgbFromLed) { openControls(ControlPage::Led); controlIndex = 7; }
        else show(Screen::Home);
    };
    const auto leaveColor = [&]() {
        if (rgbColorIsSequence) openRgbPage(RgbPage::Sequence, std::min(int(sequence.count), rgbColorIndex));
        else openRgbPage(RgbPage::Animation, 11);
    };
    if (key.back) {
        switch (rgbPage) {
            case RgbPage::Home: leave(); return;
            case RgbPage::Library: openRgbPage(RgbPage::Home); return;
            case RgbPage::Animation: openRgbPage(RgbPage::Library, unsigned(rgbProfile)); return;
            case RgbPage::Sequences: openRgbPage(RgbPage::Home, 1); return;
            case RgbPage::Sequence: openRgbPage(RgbPage::Sequences, rgbSequenceIndex); return;
            case RgbPage::Color: leaveColor(); return;
            case RgbPage::Hex: openRgbPage(RgbPage::Color, 1); return;
            case RgbPage::Events: openRgbPage(RgbPage::Home, 2); return;
            case RgbPage::Mapping: openRgbPage(RgbPage::Events); return;
            case RgbPage::Ambient: openRgbPage(RgbPage::Home, 3); return;
            case RgbPage::Diagnostics: openRgbPage(RgbPage::Home, 4); return;
            case RgbPage::Preview: openRgbPage(rgbPreviewReturn, rgbPreviewRow); return;
            case RgbPage::Reset: openRgbPage(RgbPage::Home, 6); return;
        }
    }
    switch (rgbPage) {
        case RgbPage::Home:
            scroll(count(Home));
            if (!key.enter) return;
            if (rgbRow == 0) openRgbPage(RgbPage::Library, unsigned(rgbProfile));
            else if (rgbRow == 1) openRgbPage(RgbPage::Sequences);
            else if (rgbRow == 2) openRgbPage(RgbPage::Events);
            else if (rgbRow == 3) openRgbPage(RgbPage::Ambient);
            else if (rgbRow == 4) openRgbPage(RgbPage::Diagnostics);
            else if (rgbRow == 5) {
                const auto previous = settings.rgbStudio;
                settings.rgbStudio = rgbDraft;
                if (persist()) { openRgbPage(RgbPage::Home, 5); message = "RGB preferences saved"; }
                else settings.rgbStudio = previous;
            } else if (rgbRow == 6) openRgbPage(RgbPage::Reset);
            else leave();
            return;
        case RgbPage::Library:
            scroll(unsigned(RgbProfile::Count));
            if (key.enter) { rgbProfile = RgbProfile(rgbRow); openRgbPage(RgbPage::Animation); }
            else if (key.space) {
                const auto id = RgbProfile(rgbRow);
                const auto& params = rgbDraft.profiles[rgbRow];
                startRgbPreview(rgbProfileName(id), params, colors(rgbDraft, id, params));
            }
            return;
        case RgbPage::Animation:
            scroll(count(Animation));
            if (!select) return;
            switch (rgbRow) {
                case 0: p.enabled = !p.enabled; break;
                case 1: p.brightness = range(p.brightness, 1, 100); break;
                case 2: p.stepMs = range(p.stepMs, 50, 5000, 25); break;
                case 3: p.transition = RgbTransition(cycle(unsigned(p.transition), direction, count(Transitions))); break;
                case 4: p.transitionMs = range(p.transitionMs, 0, 5000, 25); break;
                case 5: p.direction = RgbDirection(cycle(unsigned(p.direction), direction, count(Directions))); break;
                case 6: p.cycles = cycle(p.cycles, direction, 101); break;
                case 7: p.gapMs = range(p.gapMs, 0, 10000, 25); break;
                case 8: p.maxMs = range(p.maxMs, 50, MaxRgbRuntime, 1000); break;
                case 9: p.end = RgbEnd(cycle(unsigned(p.end), direction, count(Ends))); break;
                case 10: p.gamma = !p.gamma; break;
                case 11:
                    if (key.enter && (rgbProfile == RgbProfile::Breathing || rgbProfile == RgbProfile::Beacon)) {
                        rgbColorIsSequence = false; rgbColor = p.rgb; rgbPaletteIndex = 0; openRgbPage(RgbPage::Color);
                    }
                    break;
                case 12: if (rgbProfile == RgbProfile::Custom) p.sequence = cycle(p.sequence, direction, RgbSequenceCapacity); break;
                case 13: if (key.enter) startRgbPreview(rgbProfileName(rgbProfile), p, colors(rgbDraft, rgbProfile, p)); break;
            }
            return;
        case RgbPage::Sequences:
            scroll(RgbSequenceCapacity);
            if (key.enter) { rgbSequenceIndex = rgbRow; openRgbPage(RgbPage::Sequence); }
            return;
        case RgbPage::Sequence:
            scroll(sequence.count + 2);
            if (key.x && rgbRow < sequence.count) {
                const int to = constrain(rgbRow + key.x, 0, sequence.count - 1);
                if (sequence.move(rgbRow, to)) rgbRow = to;
            } else if (key.enter) {
                if (rgbRow <= sequence.count) {
                    if (rgbRow == sequence.count && sequence.count == RgbColorCapacity) { message = "All 16 color slots used"; return; }
                    rgbColorIndex = rgbRow;
                    rgbColorIsSequence = true;
                    rgbColor = rgbColorIndex < sequence.count ? sequence.colors[rgbColorIndex] : rgbPaletteColor(0);
                    rgbPaletteIndex = 0;
                    openRgbPage(RgbPage::Color);
                } else startRgbPreview("CUSTOM SEQUENCE", rgbDraft.profiles[unsigned(RgbProfile::Custom)], sequence);
            }
            return;
        case RgbPage::Color:
            scroll(rgbColorIsSequence && rgbColorIndex < sequence.count ? count(Color) : count(Color) - 1);
            if (!select) return;
            if (rgbRow == 0) {
                rgbPaletteIndex = cycle(rgbPaletteIndex, direction, RgbPaletteSize);
                rgbColor = rgbPaletteColor(rgbPaletteIndex);
            } else if (rgbRow == 1 && key.enter) {
                snprintf(rgbEntry, sizeof(rgbEntry), "%06lX", (unsigned long)rgbColor);
                rgbCancel = false;
                openRgbPage(RgbPage::Hex);
            } else if (rgbRow == 2 && key.enter) {
                RgbParams sample;
                sample.maxMs = 3000; sample.cycles = 0; sample.brightness = p.brightness;
                RgbSequence chip;
                chip.count = 1; chip.colors[0] = rgbColor;
                startRgbPreview("COLOR PREVIEW", sample, chip);
            } else if (rgbRow == 3 && key.enter) {
                if (!rgbColorIsSequence) p.rgb = rgbColor;
                else if (rgbColorIndex == sequence.count) sequence.insert(rgbColorIndex, rgbColor);
                else sequence.colors[rgbColorIndex] = rgbColor;
                leaveColor();
            } else if (rgbRow == 4 && key.enter) {
                if (sequence.erase(rgbColorIndex)) leaveColor(); else message = "Keep at least one color";
            }
            return;
        case RgbPage::Hex: {
            const auto used = strlen(rgbEntry);
            if (key.tab) rgbCancel = !rgbCancel;
            else if (key.enter) {
                if (rgbCancel) { openRgbPage(RgbPage::Color, 1); return; }
                if (used != 6) { message = "Enter 6 hex digits"; return; }
                rgbColor = strtoul(rgbEntry, nullptr, 16);
                openRgbPage(RgbPage::Color, 3);
            } else if (key.erase && used) { rgbEntry[used - 1] = 0; message = nullptr; }
            else if (used < 6 && ((key.text >= '0' && key.text <= '9') || (key.text >= 'a' && key.text <= 'f') || (key.text >= 'A' && key.text <= 'F'))) {
                rgbEntry[used] = key.text; rgbEntry[used + 1] = 0; message = nullptr;
            }
            return;
        }
        case RgbPage::Events: {
            RgbEvent list[unsigned(RgbEvent::Count)];
            scroll(available(list, batteryHardware.chargeStatus));
            if (key.enter) { rgbEvent = list[rgbRow]; openRgbPage(RgbPage::Mapping); }
            return;
        }
        case RgbPage::Mapping: {
            scroll(count(Mapping));
            if (!select) return;
            auto& m = rgbDraft.events[unsigned(rgbEvent)];
            switch (rgbRow) {
                case 0: m.enabled = !m.enabled; break;
                case 1: m.profile = RgbProfile(cycle(unsigned(m.profile), direction, unsigned(RgbProfile::Count))); break;
                case 2: m.brightness = range(m.brightness, 1, 100); break;
                case 3: m.stepMs = range(m.stepMs, 50, 5000, 25); break;
                case 4: m.cycles = range(m.cycles, 1, 100); break;
                case 5: m.maxMs = range(m.maxMs, 50, 10000, 50); break;
                case 6:
                    if (key.enter) {
                        const auto params = configuredEvent(rgbDraft, rgbEvent);
                        startRgbPreview(rgbProfileName(m.profile), params, colors(rgbDraft, m.profile, params));
                    }
                    break;
            }
            return;
        }
        case RgbPage::Ambient: {
            scroll(count(Ambient));
            if (!select) return;
            auto& a = rgbDraft.ambient;
            switch (rgbRow) {
                case 0: a.dashboard = !a.dashboard; break;
                case 1: a.profile = RgbProfile(cycle(unsigned(a.profile), direction, unsigned(RgbProfile::Count))); break;
                case 2: a.brightness = range(a.brightness, 1, 100); break;
                case 3: a.stepMs = range(a.stepMs, 50, 5000, 25); break;
                case 4: a.maxMs = range(a.maxMs, 1000, MaxAmbientRuntime, 1000); break;
                case 5: a.stopOnActivity = !a.stopOnActivity; break;
                case 6: a.resume = !a.resume; break;
                case 7:
                    if (key.enter && startAmbient(rgbDraft, millis())) message = "Ambient running";
                    else if (key.enter) message = "Ambient unavailable";
                    break;
                case 8: if (key.enter) { stopAmbient(); message = "Ambient stopped"; } break;
            }
            return;
        }
        case RgbPage::Preview:
            if (key.space && rgbPreview.frame(millis()).active) {
                if (rgbPreview.isPaused()) rgbPreview.resume(millis()); else rgbPreview.pause(millis());
                led.pauseDecoration(millis());
            } else if (key.enter) {
                if (rgbPreview.frame(millis()).active) {
                    rgbPreview.stop();
                    if (led.decorationSource() == RgbOwner::Preview) led.cancelDecoration();
                } else startRgbPreview(rgbPreviewTitle, rgbPreviewParams, rgbPreviewColors);
            }
            return;
        case RgbPage::Diagnostics:
            scroll(count(Diagnostics));
            if (!select) return;
            if (rgbRow == 7) rgbDraft.previewBoost = !rgbDraft.previewBoost;
            else if (rgbRow == 8) rgbDraft.eventBoost = !rgbDraft.eventBoost;
            else if (rgbRow == 9 && key.enter) startRgbPreview(rgbProfileName(rgbProfile), p, colors(rgbDraft, rgbProfile, p));
            return;
        case RgbPage::Reset:
            if (key.x || key.y) rgbRow = 1 - rgbRow;
            if (key.enter) {
                const bool apply = rgbRow != 0;
                if (apply) { rgbDraft = RgbStudioSettings{}; stopAmbient(); }
                openRgbPage(RgbPage::Home, 6);
                if (apply) message = "Defaults staged. Save to apply";
            }
            return;
    }
}

void App::drawRgb(bool redraw) {
    if (rgbPage == RgbPage::Preview) {
        const auto now = millis();
        if (!redraw && now - rgbRefresh < 80) return;
        rgbRefresh = now;
        const auto out = led.output(currentLed, now);
        const auto frame = rgbPreview.frame(now);
        const char* hardware = capabilities.rgbPin < 0 ? "LCD SIMULATION" : !capabilities.rgbSharesBacklight ? "RGB AVAILABLE"
            : (lastBrightness == 255 ? "SHARED LCD SUPPLY ON" : "LCD UNDER 100% / RGB OFF");
        ui.rgbPreview(rgbPreviewTitle, frame, rgbPreview.isPaused(), redraw, hardware, rgbOwnerName(out.owner));
        return;
    }
    if (!redraw && rgbPage != RgbPage::Diagnostics) return;
    if (rgbPage == RgbPage::Diagnostics) {
        if (!redraw && millis() - rgbRefresh < 500) return;
        rgbRefresh = millis();
    }
    if (rgbPage == RgbPage::Library) { ui.rgbLibrary(rgbDraft, rgbRow); return; }
    if (rgbPage == RgbPage::Hex) {
        ui.editor("CUSTOM RGB", rgbEntry, "Six hex digits", message, rgbCancel);
        return;
    }
    if (rgbPage == RgbPage::Reset) {
        ui.confirm("RESET RGB STUDIO?", "Reset RGB Studio draft", "RESET", rgbRow != 0);
        return;
    }
    ControlRow rows[RgbColorCapacity + 2];
    char labels[RgbColorCapacity][15];
    int used = 0;
    const char* title = "RGB STUDIO";
    const char* hint = "ENTER Open";
    const auto set = [&](const char* const* names, int size) {
        used = size;
        for (int i = 0; i < used; ++i) rows[i].label = names[i];
    };
    const auto& p = rgbDraft.profiles[unsigned(rgbProfile)];
    switch (rgbPage) {
        case RgbPage::Home:
            set(Home, count(Home));
            word(rows[0], "10 PROFILES");
            word(rows[1], "5 SLOTS");
            if (ambientActive) word(rows[3], "RUNNING");
            word(rows[4], rgbOwnerName(led.output(currentLed, millis()).owner));
            break;
        case RgbPage::Animation:
            title = rgbProfileName(rgbProfile);
            set(Animation, count(Animation));
            flag(rows[0], p.enabled); percent(rows[1], p.brightness); num(rows[2], p.stepMs);
            word(rows[3], Transitions[unsigned(p.transition)]); num(rows[4], p.transitionMs);
            word(rows[5], Directions[unsigned(p.direction)]);
            if (p.cycles) num(rows[6], p.cycles); else word(rows[6], "INFINITE (CAPPED)");
            num(rows[7], p.gapMs); snprintf(rows[8].value, sizeof(rows[8].value), "%lu.%03lu",
                (unsigned long)(p.maxMs / 1000), (unsigned long)(p.maxMs % 1000));
            word(rows[9], Ends[unsigned(p.end)]); flag(rows[10], p.gamma);
            if (rgbProfile == RgbProfile::Breathing || rgbProfile == RgbProfile::Beacon) swatch(rows[11], p.rgb); else word(rows[11], "PROFILE PALETTE");
            if (rgbProfile == RgbProfile::Custom) num(rows[12], p.sequence + 1); else word(rows[12], "--");
            hint = "< > Adjust  ENTER Select";
            break;
        case RgbPage::Sequences:
            title = "CUSTOM SEQUENCES";
            used = RgbSequenceCapacity;
            for (int i = 0; i < used; ++i) {
                snprintf(labels[i], sizeof(labels[i]), "Sequence %u", unsigned(i + 1));
                rows[i].label = labels[i];
                snprintf(rows[i].value, sizeof(rows[i].value), "%u colors", rgbDraft.sequences[i].count);
            }
            break;
        case RgbPage::Sequence: {
            title = "SEQUENCE EDITOR";
            const auto& seq = rgbDraft.sequences[rgbSequenceIndex];
            for (int i = 0; i < seq.count; ++i) {
                snprintf(labels[i], sizeof(labels[i]), "Color %02u", unsigned(i + 1));
                rows[used].label = labels[i];
                swatch(rows[used++], seq.colors[i]);
            }
            rows[used++].label = "Add color";
            rows[used++].label = "Preview sequence";
            hint = "< > Move  ENTER Edit";
            break;
        }
        case RgbPage::Color:
            title = "COLOR EDITOR";
            set(Color, rgbColorIsSequence && rgbColorIndex < rgbDraft.sequences[rgbSequenceIndex].count ? count(Color) : count(Color) - 1);
            word(rows[0], rgbPaletteName(rgbPaletteIndex)); swatch(rows[1], rgbColor);
            hint = "< > Palette  ENTER Select";
            break;
        case RgbPage::Events: {
            title = "EVENT ANIMATIONS";
            RgbEvent list[unsigned(RgbEvent::Count)];
            used = available(list, batteryHardware.chargeStatus);
            for (int i = 0; i < used; ++i) {
                rows[i].label = rgbEventName(list[i]);
                const auto& m = rgbDraft.events[unsigned(list[i])];
                word(rows[i], m.enabled ? rgbProfileName(m.profile) : eventOwner(list[i]) >= RgbOwner::Alert ? "SYSTEM" : "OFF");
            }
            break;
        }
        case RgbPage::Mapping: {
            title = rgbEventName(rgbEvent);
            set(Mapping, count(Mapping));
            const auto& m = rgbDraft.events[unsigned(rgbEvent)];
            flag(rows[0], m.enabled); word(rows[1], rgbProfileName(m.profile)); percent(rows[2], m.brightness);
            num(rows[3], m.stepMs); num(rows[4], m.cycles); num(rows[5], m.maxMs);
            hint = "< > Adjust  ENTER Select";
            break;
        }
        case RgbPage::Ambient: {
            title = "AMBIENT LIGHT";
            set(Ambient, count(Ambient));
            const auto& a = rgbDraft.ambient;
            flag(rows[0], a.dashboard); word(rows[1], rgbProfileName(a.profile)); percent(rows[2], a.brightness);
            num(rows[3], a.stepMs); num(rows[4], a.maxMs / 1000); flag(rows[5], a.stopOnActivity); flag(rows[6], a.resume);
            word(rows[7], ambientActive ? "RUNNING" : "START");
            hint = "< > Adjust  ENTER Select";
            break;
        }
        case RgbPage::Diagnostics: {
            title = "RGB DIAGNOSTICS";
            set(Diagnostics, count(Diagnostics));
            const auto out = led.output(currentLed, millis());
            word(rows[0], boardName());
            if (capabilities.rgbPin < 0) word(rows[1], "UNAVAILABLE"); else num(rows[1], capabilities.rgbPin);
            word(rows[2], capabilities.rgbSharesBacklight ? "LCD coupled" : capabilities.rgbPin < 0 ? "--" : "Separate supply");
            word(rows[3], rgbOwnerName(out.owner)); swatch(rows[4], out.rgb);
            num(rows[5], ESP.getFreeHeap()); num(rows[6], ESP.getMaxAllocHeap());
            flag(rows[7], rgbDraft.previewBoost); flag(rows[8], rgbDraft.eventBoost);
            hint = capabilities.rgbSharesBacklight ? "LCD boost raises power" : "ENTER Test";
            break;
        }
        default: return;
    }
    ui.controls(ControlPage::RgbStudio, rows, used, rgbRow, message ? message : hint, title);
}

}
