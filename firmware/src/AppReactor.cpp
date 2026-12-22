#include "App.h"
#include <algorithm>
#ifndef MNX_HOST
#include <freertos/task.h>
#endif

namespace mnx {
using namespace reactor;

namespace {
enum Page { Main, Visuals, Lights, Audio, Display, Lighting, Outputs, Diagnostics, Colors, Cuts };
constexpr const char* Pages[] = {"AUDIO REACTOR / MIC OFF", "VISUALIZER", "MUSIC REACTIVE LED", "AUDIO SETTINGS",
    "DISPLAY SETTINGS", "LED SETTINGS", "OUTPUT MODE", "REACTOR DIAGNOSTICS", "FREQUENCY COLORS", "BAND EDGES"};
constexpr const char* VisualsList[] = {"Oscilloscope","Spectrum analyzer","Radial reactor","Analog VU meter","Digital VU meter","Spectrogram"};
constexpr const char* LightsList[] = {"Volume reactive","Beat flash","Bass reactor","Spectrum color","Rainbow beat","Ambient pulse"};
constexpr const char* OutputsList[] = {"Display only","LED only","Display + LED"};
constexpr const char* Themes[] = {"Neon", "CRT", "Synth", "Fire"};
constexpr const char* Maps[] = {"Dominant", "Weighted", "Single"};
constexpr const char* Meters[] = {"Peak / RMS","Dominant freq.","Onsets","Last view FPS","DSP + draw time",
    "Free heap","Min heap","Largest block","Loop stack free","LED supply","Input blocks/s","Max block age"};
constexpr unsigned counts[] = {9,6,6,12,5,8,3,12,6,5};
constexpr unsigned first[] = {0,Visual,Light,Sensitivity,Theme,LedLevel,Output,0,Low,Cut1};
constexpr const char* const* lists[] = {nullptr,VisualsList,LightsList,nullptr,nullptr,nullptr,OutputsList};
bool choices(int page) { return page==Visuals || page==Lights || page==Outputs; }
unsigned field(int page, int row) {
    if (page==Audio && row>=10) return Resume+row-10;
    return first[page]+row;
}

void describe(ControlRow& row, unsigned id, uint8_t v) {
    row.label = option(id).title;
    const char* text = nullptr;
    if (id==Theme) text = Themes[v];
    else if (id==Mapping) text = Maps[v];
    else if (id==Solo) text = option(Low+v).title;
    else if (id>=Low && id<=High) {
        text = rgbPaletteName(v);
        row.swatch = rgbPaletteColor(v);
    } else if (id==Auto || id==Grid || id==Persistence || id==Resume) text = v ? "ON" : "OFF";
    if (text) { snprintf(row.value,sizeof(row.value),"%s",text); return; }
    unsigned number=v;
    const char* suffix = "%";
    if (id>=Cut1 && id<=Cut5) { number*=25; suffix=" Hz"; }
    else if (id==Resolution) { number=256u<<v; suffix=""; }
    else if (id==Bands) { number=8u<<v; suffix=""; }
    else if (id==Interval || id==Flash) { number*=id==Flash ? 50 : 100; suffix=" ms"; }
    else if (id==Gain) suffix="x";
    else if (id==Fps) suffix=" FPS";
    else if (id==Timeout) suffix=" min";
    else if (id==Gate) { number*=16; suffix=" RMS"; }
    else if (id==Decay) suffix="/block";
    snprintf(row.value,sizeof(row.value),"%u%s",number,suffix);
}
}

bool App::reactorLedAllowed() const {
    return capabilities.rgbPin >= 0 && !power.dark() && !rgbLowBattery()
        && (!capabilities.rgbSharesBacklight || (power.state()==PowerState::Active
            && (reactorDraft[Brightness]==100 || settings.rgbStudio.eventBoost)));
}

void App::startReactor() {
    if (screen != Screen::Reactor || reacting || session || power.dark() || recovering
        || time.alert().kind != AlertKind::None || rgbLowBattery()) {
        message = rgbLowBattery() ? "Low battery" : "Audio unavailable";
        return;
    }
    sound.cancel();
    M5Cardputer.Speaker.end();
    if (!acquireMic(MicOwner::Reactor, Rate)) { message = "Microphone unavailable"; return; }
    stopAmbient();
    reacting = true;
    reactorPage = reactorRow = 0;
    reactorFull = false;
    reactorFrameCost = 0;
    reactorBlocks = reactorRate = reactorMaxAge = 0;
    reactorFrames = reactorFps = reactorBusy = reactorLoad = 0;
    reactorWindow = reactorIdle = reactorQueued = millis();
    reactorDrawn = reactorIdle - 200;
    dirty = true;
    message = nullptr;
    if (!queueMic(MicOwner::Reactor, analysis.pcm, Samples)) stopReactor("Microphone error");
}

void App::stopReactor(const char* reason) {
    led.cancelRealtime();
    if (reacting) releaseMic(MicOwner::Reactor);
    reacting = false;
    reactorPage = reactorRow = 0;
    analysis.reset();
    dirty = true;
    message = reason;
}

void App::updateReactor(uint32_t now) {
    if (power.dark() || rgbLowBattery() || now - reactorIdle >= reactorDraft[Timeout]*60000u) {
        stopReactor(rgbLowBattery() ? "Low battery" : "Idle timeout");
        return;
    }
    const unsigned age = now - reactorQueued;
    reactorMaxAge = std::max(reactorMaxAge, age);
    if (age >= 250) { stopReactor("Stale microphone input"); return; }
    if (!reactorLedAllowed()) led.cancelRealtime();
    if (micPending()) return;
    const auto start = micros();
    analysis.process(reactorDraft, now);
    if (reactorDraft[Output] && reactorLedAllowed())
        led.submitRealtime(analysis.rgb, now, 250 - age);
    reactorQueued = millis();
    if (!queueMic(MicOwner::Reactor, analysis.pcm, Samples)) stopReactor("Microphone error");
    ++reactorBlocks;
    reactorBusy += micros() - start;
    const unsigned elapsed=now-reactorWindow;
    if (elapsed>=1000) {
        reactorRate = (1000*reactorBlocks+elapsed/2)/elapsed;
        if (reactorPage != Diagnostics) {
            reactorFps = (1000*reactorFrames+elapsed/2)/elapsed;
            reactorLoad = std::min(100u, reactorBusy/(elapsed*10));
        }
        reactorBlocks = reactorFrames = reactorBusy = 0;
        reactorWindow = now;
    }
}

void App::handleReactor(const Key& key) {
    reactorIdle = millis();
    message = nullptr;
    if (reacting) {
        if (key.back || key.enter) stopReactor();
        else if (key.tab || key.text=='1' || key.text=='2') {
            reactorPage = reactorPage ? Main : Diagnostics;
            reactorRow = 0;
            reactorBlocks = reactorFrames = reactorBusy = 0;
            reactorWindow = millis();
        }
        else if (reactorPage == Diagnostics) {
            const int n=counts[Diagnostics];
            reactorRow = (reactorRow+n+key.y)%n;
        } else if (key.y) reactorDraft.adjust(Sensitivity, -key.y);
        else if (key.x) reactorDraft.adjust(Visual, key.x);
        else if (key.space || key.text=='3' || key.text=='4') reactorFull = !reactorFull;
        return;
    }
    if (key.back) {
        if (reactorPage==Main) show(Screen::Home);
        else if (reactorPage>=Colors) { reactorRow=reactorPage-Colors+6; reactorPage=Lighting; }
        else { reactorRow=reactorPage; reactorPage=Main; }
        return;
    }
    const int n=counts[reactorPage];
    reactorRow=(reactorRow+n+key.y)%n;
    if (reactorPage==Main) {
        if (key.enter && !reactorRow) startReactor();
        else if ((key.enter && reactorRow==8) || key.tab) {
            const auto previous = settings.reactorPrefs;
            settings.reactorPrefs = reactorDraft;
            if (persist()) message = "Reactor settings saved";
            else settings.reactorPrefs = previous;
        } else if (key.enter) {
            reactorPage = reactorRow;
            reactorRow = choices(reactorPage) ? reactorDraft[first[reactorPage]] : 0;
        } else if (key.x && choices(reactorRow)) reactorDraft.adjust(first[reactorRow], key.x);
    } else if (choices(reactorPage)) {
        if (key.enter) {
            reactorDraft.data[first[reactorPage]]=reactorRow;
            reactorRow=reactorPage;
            reactorPage=Main;
        }
    } else if (reactorPage==Lighting && reactorRow>=6) {
        if (key.enter) { reactorPage=Colors+reactorRow-6; reactorRow=0; }
    } else if (reactorPage!=Diagnostics && (key.x || key.enter))
        reactorDraft.adjust(field(reactorPage,reactorRow),key.x ? key.x : 1);
}

void App::drawReactor() {
    const auto now=millis();
    const bool limited = reactorDraft[Output] && !reactorLedAllowed();
    const bool ledOnly = reactorDraft[Output]==1 && !limited;
    const unsigned period = reactorPage==Diagnostics ? 250u : ledOnly ? 500u
        : std::max(1000u/reactorDraft[Fps],reactorFrameCost*2);
    if (!dirty && ((!reacting && reactorPage!=Diagnostics) || now-reactorDrawn<period)) return;
    reactorDrawn = now;
    const auto start = micros();
    if (reacting && reactorPage!=Diagnostics) {
        ui.reactorView(analysis,reactorDraft,ledOnly,reactorFull,limited);
        const auto cost = micros()-start;
        reactorFrameCost = std::min<unsigned>(100u,(cost+999u)/1000u);
        reactorBusy += cost;
        ++reactorFrames;
        return;
    }
    ControlRow rows[12];
    const char* tip = "Arrows adjust / ENTER Set";
    const auto n=counts[reactorPage];
    if (reactorPage==Main) {
        rows[0].label="START"; strcpy(rows[0].value,"MIC OFF");
        for (int i=1; i<=7; ++i) {
            rows[i].label=Pages[i];
            if (choices(i)) strcpy(rows[i].value,lists[i][reactorDraft[first[i]]]);
            else strcpy(rows[i].value,">");
        }
        rows[2].label="MUSIC LED";
        rows[7].label="DIAGNOSTICS";
        rows[8].label="SAVE SETTINGS";
        tip=limited ? (capabilities.rgbPin<0 ? "LED unavailable" : "LED needs LCD 100% or boost")
            : !reactorRow ? "ENTER Start / TAB Save" : "ENTER Set / TAB Save";
    } else if (choices(reactorPage)) {
        for (unsigned i=0; i<n; ++i) {
            rows[i].label=lists[reactorPage][i];
            if (reactorDraft[first[reactorPage]]==i) strcpy(rows[i].value,"SELECTED");
        }
        tip="ENTER Select";
    } else if (reactorPage==Diagnostics) {
        for (unsigned i=0; i<n; ++i) {
            rows[i].label=Meters[i];
            if (i<5) strcpy(rows[i].value,"--");
        }
        if (reacting) {
            snprintf(rows[0].value,22,"%u / %u",analysis.peak,analysis.rms);
            snprintf(rows[1].value,22,"%u Hz",analysis.hz);
            snprintf(rows[2].value,22,"%u",analysis.beats);
        }
        snprintf(rows[3].value,22,"%u",reactorFps);
        snprintf(rows[4].value,22,"%u%%",reactorLoad);
        snprintf(rows[5].value,22,"%u",unsigned(ESP.getFreeHeap()));
        snprintf(rows[6].value,22,"%u",unsigned(ESP.getMinFreeHeap()));
        snprintf(rows[7].value,22,"%u",unsigned(ESP.getMaxAllocHeap()));
#ifndef MNX_HOST
        snprintf(rows[8].value,22,"%u",unsigned(uxTaskGetStackHighWaterMark(nullptr)));
#else
        strcpy(rows[8].value,"--");
#endif
        strcpy(rows[9].value,capabilities.rgbPin<0 ? "UNAVAILABLE" : !capabilities.rgbSharesBacklight
            ? "INDEPENDENT" : reactorLedAllowed() ? "SHARED / ON" : "NEEDS LCD 100%");
        snprintf(rows[10].value,22,"%u",reactorRate);
        snprintf(rows[11].value,22,"%u ms",reactorMaxAge);
        tip=reacting ? "TAB View / ENTER or DEL Stop" : "Start then TAB for meters";
    } else {
        for (unsigned i=0; i<n; ++i) {
            if (reactorPage==Lighting && i>=6) {
                rows[i].label=Pages[Colors+i-6]; strcpy(rows[i].value,">");
            } else {
                const auto id=field(reactorPage,i);
                describe(rows[i],id,reactorDraft[id]);
            }
        }
        if (reactorPage==Cuts) tip="Upper edges / high to 8 kHz";
    }
    ui.controls(ControlPage::RgbStudio,rows,n,reactorRow,message ? message : tip,
        reacting ? "MIC LIVE / NOT RECORDING" : Pages[reactorPage]);
}
}
