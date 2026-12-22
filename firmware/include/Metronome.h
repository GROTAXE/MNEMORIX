#pragma once
#include <stdint.h>

namespace mnx { namespace metro {
enum Option { Meter, Unit, Division, Accent, SoundOn, Voice, Volume, LedOn, Mode, Pattern,
              Color, AccentColor, Level, Duration, Visual, Intensity, ScreenOff, Options };
enum Beat { Rest, Normal, Strong, Sub };
constexpr uint8_t limits[]={8,3,4,1,1,5,100,1,2,7,9,9,100,200,6,3,1};
constexpr uint8_t counts[]={1,2,3,4,5,6,7,9,12};
constexpr unsigned Slots=3;
struct Settings {
    uint16_t bpm=120;
    uint8_t v[Options]={3,0,0,1,1,0,55,0,0,1,8,0,30,50,0,1,0};
    uint8_t beats[12]={Strong,Normal,Normal,Normal,Normal,Normal,Normal,Normal,Normal,Normal,Normal,Normal};
    uint8_t colors[12]={0,0,0,5,0,0,0,0,0,0,0,0};
    unsigned length() const { return counts[v[Meter]]; }
};
struct Preset { char name[13]={}; Settings cfg; };
struct Book { Settings current; Preset slots[Slots]; };
struct Event {
    uint32_t bar=0;
    uint8_t beat=0, part=0, kind=Rest;
    uint64_t at=0, next=0, beatAt=0, beatEnd=0;
};
class Engine {
    uint64_t origin=0, base=0, next=0, lastTick=UINT64_MAX;
    uint32_t period=0, speed=1;
    uint64_t timeAt(uint64_t unit) const { return origin+((unit-base)*period+speed-1)/speed; }
public:
    void start(uint64_t now,const Settings&);
    void configure(uint64_t now,const Settings&);
    bool poll(uint64_t now,const Settings&,Event&);
    void refresh(uint64_t now) { next=now; }
    uint64_t deadline() const { return next; }
};
class Tap {
    uint32_t last=0, samples[5]={};
    unsigned count=0, slot=0;
    bool started=false;
public:
    unsigned press(uint32_t nowMs);
};
uint32_t colorAt(const Settings&, const Event&);
struct Click { unsigned hz,ms; };
Click click(const Settings&,unsigned kind);
} }
