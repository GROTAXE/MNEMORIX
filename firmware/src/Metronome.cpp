#include "Metronome.h"
#include <algorithm>
namespace mnx { namespace metro {
// Twelve ticks per notated beat represent straight, triplet and 2:1 swing.
void Engine::start(uint64_t now,const Settings& c) {
    origin=next=now; base=0; period=0; lastTick=UINT64_MAX;
    configure(now,c);
}
void Engine::configure(uint64_t now,const Settings& c) {
    unsigned eighths=c.v[Meter]<5 ? 2 : 1;
    unsigned unit=c.v[Unit]==0 ? eighths : c.v[Unit]==1 ? 2 : c.v[Unit]==2 ? 3 : 1;
    unsigned p=60000000u*eighths, s=12u*c.bpm*unit;
    if (p==period && s==speed) return;
    if (period) {
        uint64_t elapsed=(now-origin)*speed;
        base+=elapsed/period;
        // Transfer the fractional tick to the new tempo as well.
        origin=now-std::min(now,(elapsed%period)*p/(uint64_t(period)*s));
        next=now;
    }
    period=p; speed=s;
}
bool Engine::poll(uint64_t now,const Settings& c,Event& out) {
    if (now<next) return false;
    const uint64_t tick=base+(now-origin)*speed/period, beat=tick/12;
    const unsigned within=tick%12, div=c.v[Division];
    const unsigned step=div==0 ? 12 : div==1 ? 6 : div==2 ? 4 : 3;
    const unsigned part=div==4 ? unsigned(within>=8) : within/step;
    const unsigned offset=div==4 ? part*8 : part*step;
    const uint64_t first=beat*12;
    // A tempo edit can put the current beat start before the rebase tick.
    auto stamp=[&](uint64_t t) { return t>=base ? timeAt(t) : origin-std::min(origin,(base-t)*period/speed); };
    next=timeAt(first+(div==4 ? (part ? 12 : 8) : offset+step));
    if (lastTick!=UINT64_MAX && first+offset<=lastTick) return false;
    lastTick=first+offset;
    const unsigned index=beat%c.length();
    out.bar=beat/c.length()+1; out.beat=index; out.part=part;
    out.kind=c.beats[index]==Rest ? Rest : part ? Sub :
        c.beats[index]==Strong && c.v[Accent] ? Strong : Normal;
    out.at=stamp(first+offset); out.next=next;
    out.beatAt=stamp(first); out.beatEnd=timeAt(first+12);
    return true;
}
unsigned Tap::press(uint32_t now) {
    uint32_t delta=now-last;
    if (!started || delta>3200) { started=true; count=slot=0; last=now; return 0; }
    if (delta<200) return 0;
    last=now;
    if (delta>3000) { count=slot=0; return 0; }
    samples[slot++%5]=delta;
    count=std::min(count+1,5u);
    uint32_t copy[5];
    std::copy(samples,samples+count,copy); std::sort(copy,copy+count);
    unsigned middle=(copy[(count-1)/2]+copy[count/2])/2;
    return (60000+middle/2)/middle;
}
Click click(const Settings& c,unsigned kind) {
    constexpr uint16_t hz[]={1450,820,2150,1070,590,700};
    constexpr uint8_t ms[]={15,25,10,9,22,18};
    return {hz[c.v[Voice]]*(kind==Strong ? 3u : kind==Sub ? 1u : 2u)/2,
            ms[c.v[Voice]]/(kind==Sub ? 2u : 1u)};
}
uint32_t colorAt(const Settings& c,const Event& e) {
    constexpr uint32_t palette[]={0xffffff,0xff293c,0xff7000,0xffc040,0x24ff60,
                                 0x367aff,0x9750ff,0xff3194,0x00e5cc,0};
    unsigned i=c.v[Color];
    switch(c.v[Pattern]) {
        case 1: if(e.kind==Strong) i=c.v[AccentColor]; break;
        case 2: i=e.beat%2 ? 5 : 0; break;
        case 3: i=6+e.beat%3; break;
        case 4: i=e.beat%3==0 ? 1 : e.beat%3==1 ? 3 : 4; break;
        case 5: i=1+e.beat%8; break;
        case 6: if(e.kind!=Rest) i=9; break;
        case 7: i=c.colors[e.beat]; break;
    }
    return palette[i];
}
} }
