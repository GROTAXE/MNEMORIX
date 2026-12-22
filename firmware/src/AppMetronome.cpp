#include "App.h"
#include "MetroOutput.h"
#include "UsbAudio.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace mnx {
using namespace metro;
namespace {
const char* const meters[]={"1/4","2/4","3/4","4/4","5/4","6/8","7/8","9/8","12/8"};
const char* const units[]={"Meter beat","Quarter","Dotted quarter","Eighth"};
const char* const divisions[]={"Quarter","Eighth","Triplet","Sixteenth","Swing"};
const char* const voices[]={"Classic","Woodblock","Digital","Mechanical","8-bit","Soft Click"};
const char* const modes[]={"Flash","Soft Pulse","Hold"};
const char* const patterns[]={"Single","Accent","White / Blue","Synthwave","Traffic","Rainbow","Silent beats","Custom"};
const char* const colors[]={"White","Red","Orange","Yellow","Green","Blue","Purple","Pink","Cyan","OFF"};
const char* const visuals[]={"Beat dots","Pendulum","Progress bar","Beat counter","Screen pulse","Rhythm circle","OFF"};
const char* const onOff[]={"OFF","ON"};
const char* const beatNames[]={"Rest","Normal","Accent"};
const char* const names[]={"Time signature","BPM unit","Subdivision","Accent","Sound","Profile","Volume %",
    "LED","Pulse mode","Pattern","Single color","Accent color","Brightness %","Pulse ms","Visual","Pulse intensity","Allow LCD off"};
const char* const* const choices[]={meters,units,divisions,onOff,onOff,voices,nullptr,onOff,modes,patterns,
    colors,colors,nullptr,nullptr,visuals,nullptr,onOff};
const char* const menuNames[]={"Rhythm","Sound","RGB LED","Display","Presets","Power / save"};
const char* const slotActions[]={"Load","Save here","Rename","Delete"};
constexpr int wrap(int value,int n) { return (value+n)%n; }
}

void App::stopBeat() {
    if (!beatRun) return;
    halt(); beatRun=false; beatPreviewCount=0; beatEvent={};
    led.cancelRealtime(); power.release(PowerOwner::Playback);
    dirty=true;
}

void App::startBeat(unsigned preview) {
    stopBeat();
    if (session || battery.status().critical || time.alert().kind!=AlertKind::None) {
        message="Recording, battery or alert"; return;
    }
    sound.cancel();
    if (player.state()!=PlayState::Closed) player.close();
    usbAudio::stop();
    auto cfg=settings.metronome.current;
    if (preview==1) cfg.v[SoundOn]=1;
    if (preview==2) { cfg.v[SoundOn]=0; cfg.v[LedOn]=1; }
    const unsigned limit=preview==1 ? 1 : preview==2 ? cfg.length() : 0;
    if (!setIdleCpu(false) || !launch(cfg,limit)) { message="Cannot start beat worker"; return; }
    beatRun=true;
    beatPreviewCount=limit;
    message=nullptr;
    power.acquire(PowerOwner::Playback);
    dirty=true;
}

void App::serviceBeat() {
    const auto now=nowUs();
    beatEvent=latest();
    const auto& c=settings.metronome.current;
    if (beatPreviewCount && beatEvent.bar==UINT32_MAX) { stopBeat(); return; }
    if ((!c.v[LedOn] && !(beatPreviewCount && beatPage==BeatPage::Light)) || !beatEvent.bar || now<beatEvent.at) {
        led.cancelRealtime(); return;
    }
    auto duration=beatEvent.next-beatEvent.at;
    if (c.v[Mode]!=2) duration=std::min<uint64_t>(duration,1000u*c.v[Duration]);
    const auto age=now-beatEvent.at;
    if (age>=duration) { led.cancelRealtime(); return; }
    unsigned gain=c.v[Level]*255/100;
    if (c.v[Mode]==1) gain=gain*(duration-age)/duration;
    led.submitRealtime(dimRgb(colorAt(c,beatEvent),gain),millis(),std::min<uint64_t>(250,(duration-age+999)/1000));
}

unsigned App::beatRows(ControlRow* rows) const {
    const auto& book=settings.metronome;
    const auto& c=book.current;
    unsigned n=0;
    auto row=[&](const char* label,const char* value="") {
        if (rows) { rows[n].label=label; snprintf(rows[n].value,sizeof(rows[n].value),"%s",value); }
        ++n;
    };
    auto option=[&](unsigned i) {
        char num[12]; snprintf(num,sizeof(num),"%u",c.v[i]);
        row(names[i],choices[i] ? choices[i][c.v[i]] : num);
    };
    switch(beatPage) {
        case BeatPage::Menu: for(auto name:menuNames) row(name); break;
        case BeatPage::Rhythm:
            row("Enter BPM"); row("Tap tempo");
            for (int i=Meter;i<=Accent;++i) option(i);
            row("Custom beats"); break;
        case BeatPage::Sound:
            for (int i=SoundOn;i<=Volume;++i) option(i);
            option(Accent); row("Preview sound"); break;
        case BeatPage::Light:
            for (int i=LedOn;i<=Duration;++i) option(i);
            row("Custom colors"); row("Preview pattern"); break;
        case BeatPage::Display: option(Visual); option(Intensity); break;
        case BeatPage::Power: option(ScreenOff); row("Save settings"); row("Restore defaults"); break;
        case BeatPage::Presets:
            for(const auto& p:book.slots) row(*p.name ? p.name : "Empty preset");
            break;
        case BeatPage::Slot: for(auto a:slotActions) row(a); break;
        case BeatPage::Accents: case BeatPage::Colors:
            for(unsigned i=0;i<c.length();++i) {
                char value[22];
                snprintf(value,sizeof(value),"%u  %s",i+1,beatPage==BeatPage::Colors ? colors[c.colors[i]] : beatNames[c.beats[i]]);
                row("Beat",value);
            }
            break;
        default: break;
    }
    return n;
}
void App::handleBeat(Key k) {
    auto& book=settings.metronome;
    auto& c=book.current;
    auto& preset=book.slots[beatSlot];
    auto page=[&](BeatPage p){ if (beatPreviewCount) stopBeat(); beatPage=p; beatRow=0; message=nullptr; };
    auto changed=[&](){ if (beatPreviewCount) stopBeat(); beatChanged=true; if (beatRun) update(c); };
    auto bpm=[&](int value){ c.bpm=std::max(20,std::min(300,value)); changed(); };
    auto tap=[&](){ unsigned value=beatTap.press(millis()); if(value) bpm(value); };
    auto save=[&](){ if (persist()) { beatChanged=false; message="Saved"; } };
    char ch=k.text;
    if (beatPage==BeatPage::Name || beatPage==BeatPage::Bpm) {
        const bool naming=beatPage==BeatPage::Name;
        size_t used=strlen(beatText);
        if(k.back || (k.enter && editorCancel)) { page(naming ? BeatPage::Slot : BeatPage::Main); return; }
        if(k.tab) { editorCancel=!editorCancel; return; }
        if(k.enter) {
            if(naming && used) { strcpy(preset.name,beatText); changed(); page(BeatPage::Slot); save(); }
            else if (!naming && atoi(beatText)>=20 && atoi(beatText)<=300) { bpm(atoi(beatText)); page(BeatPage::Main); }
            else message=naming ? "Enter a name" : "Enter 20-300";
        } else if(k.erase && used) beatText[used-1]=0;
        else if(ch>=32 && ch<=126 && used<(naming ? 12u : 3u) && (naming || (ch>='0' && ch<='9'))) {
            beatText[used]=ch; beatText[used+1]=0;
        }
        return;
    }
    if(ch>='A' && ch<='Z') ch+='a'-'A';
    if(k.back) {
        if(beatPage==BeatPage::Main) {
            stopBeat();
            bool failed=beatChanged && storage.ready() && !persist();
            if (!failed && storage.ready()) beatChanged=false;
            show(Screen::Home);
            if(failed) notice("METRONOME","Settings saved in RAM only",Screen::Home);
        } else if(beatPage==BeatPage::Slot) page(BeatPage::Presets);
        else if(beatPage==BeatPage::Accents) page(BeatPage::Rhythm);
        else if(beatPage==BeatPage::Colors) page(BeatPage::Light);
        else page(beatPage==BeatPage::Menu ? BeatPage::Main : BeatPage::Menu);
        return;
    }
    if (beatPage==BeatPage::Main) {
        if(k.space) { if(beatRun) stopBeat(); else startBeat(); }
        else if(k.x || k.y) bpm(c.bpm+5*k.x-k.y);
        else if(ch=='t' || ch=='b') tap();
        else if(ch=='p') page(BeatPage::Presets);
        else if(k.enter) page(BeatPage::Menu);
        else if(ch>='0' && ch<='9') { page(BeatPage::Bpm); editorCancel=false; beatText[0]=ch; beatText[1]=0; }
        else if(ch=='s' || ch=='l' || ch=='v' || ch=='m') {
            unsigned i=ch=='s' ? SoundOn : ch=='l' ? LedOn : ch=='v' ? Visual : Meter;
            c.v[i]=wrap(c.v[i]+1,limits[i]+1); changed();
        }
        return;
    }
    if(k.y) { beatRow=wrap(beatRow+k.y,beatRows()); return; }
    if(!k.enter && !k.x) return;
    const int d=k.x ? k.x : 1;
    int i=-1;
    switch (beatPage) {
        case BeatPage::Menu: if(k.enter) page(BeatPage(int(BeatPage::Rhythm)+beatRow)); return;
        case BeatPage::Rhythm:
            if(beatRow==0) { *beatText=0; editorCancel=false; page(BeatPage::Bpm); return; }
            if(beatRow==1) { tap(); return; }
            if(beatRow==6) { page(BeatPage::Accents); return; }
            i=beatRow-2; break;
        case BeatPage::Sound:
            if(beatRow==4) { startBeat(1); return; }
            i=beatRow==3 ? Accent : SoundOn+beatRow; break;
        case BeatPage::Light:
            if(beatRow==Duration-LedOn+1) { page(BeatPage::Colors); return; }
            if(beatRow==Duration-LedOn+2) { startBeat(2); return; }
            i=LedOn+beatRow; break;
        case BeatPage::Display: i=Visual+beatRow; break;
        case BeatPage::Power:
            if(beatRow==1) { save(); return; }
            if(beatRow==2) { c=Settings{}; changed(); return; }
            i=ScreenOff; break;
        case BeatPage::Presets: beatSlot=beatRow; page(BeatPage::Slot); return;
        case BeatPage::Slot:
            if(!k.enter) return;
            if(beatRow!=1 && !*preset.name) { message="Empty preset"; return; }
            if(beatRow==0) { c=preset.cfg; changed(); page(BeatPage::Main); }
            else if(beatRow==1) {
                if(!*preset.name) snprintf(preset.name,sizeof(preset.name),"Preset %u",beatSlot+1);
                preset.cfg=c; beatChanged=true; save();
            } else if(beatRow==2) { strcpy(beatText,preset.name); editorCancel=false; page(BeatPage::Name); }
            else { preset.name[0]=0; beatChanged=true; page(BeatPage::Presets); save(); }
            return;
        case BeatPage::Accents: c.beats[beatRow]=wrap(c.beats[beatRow]+d,3); changed(); return;
        case BeatPage::Colors: {
            c.colors[beatRow]=wrap(c.colors[beatRow]+d,10);
            c.v[Pattern]=7; changed();
            if (!beatRun) {
                Event sample; sample.beat=beatRow;
                led.submitRealtime(dimRgb(colorAt(c,sample),c.v[Level]*255/100),millis(),200);
            }
            return;
        }
        default: return;
    }
    int step=i==Duration || i==Volume || i==Level ? 5 : 1;
    if(step==1) c.v[i]=wrap(c.v[i]+d,limits[i]+1);
    else c.v[i]=std::max(i==Duration ? 5 : 0,std::min(int(limits[i]),c.v[i]+d*step));
    changed();
}
void App::drawBeat() {
    const uint64_t now=nowUs();
    if (beatPage==BeatPage::Main) {
        if (!dirty && (!beatRun || settings.metronome.current.v[Visual]==6 || millis()-refresh<32)) return;
        ui.metronome(settings.metronome.current,beatEvent,beatRun,now,dirty,message);
    } else if (dirty) {
        if (beatPage==BeatPage::Bpm || beatPage==BeatPage::Name)
            ui.editor("MMX METRONOME",beatText,beatPage==BeatPage::Bpm ? "Tempo 20-300 BPM" : "Preset name",message,editorCancel);
        else {
            ControlRow rows[12];
            unsigned count=beatRows(rows);
            const char* heading=beatPage>=BeatPage::Rhythm && beatPage<=BeatPage::Power ?
                menuNames[int(beatPage)-int(BeatPage::Rhythm)] : "MMX METRONOME";
            ui.controls(ControlPage::Time,rows,count,beatRow,message ? message : "ARROWS change   DEL back",heading);
        }
    }
    dirty=false; refresh=millis();
}
}
