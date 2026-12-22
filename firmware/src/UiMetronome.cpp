#include "Ui.h"
#include <algorithm>
#include <cmath>

namespace mnx {
void Ui::metronome(const metro::Settings& c,const metro::Event& e,bool running,uint64_t now,bool full,const char* status) {
    constexpr uint16_t bg=0x0842, ink=0xcf5c, cyan=0x0719, accent=0xfb92, rail=0x2208;
    auto& lcd=*target;
    char s[44];
    if (full) {
        clear(); top(Product);
        text("MMX METRONOME",7,27,cyan);
        right(running ? "RUNNING" : "STOPPED",233,27,running ? cyan : ink);
        snprintf(s,sizeof(s),"%u",c.bpm); text(s,8,47,ink,3);
        snprintf(s,sizeof(s),"BPM   %u/%u",c.length(),c.v[metro::Meter]<5 ? 4 : 8);
        text(s,8,77,cyan);
        snprintf(s,sizeof(s),"SND %s  LED %s  VIS %s",c.v[metro::SoundOn] ? "ON":"OFF",
            c.v[metro::LedOn] ? "ON":"OFF",c.v[metro::Visual]==6 ? "OFF":"ON");
        text(status ? status : s,8,105,ink); footer("SPACE Run  B Tap","ENTER Setup");
    }
    const unsigned mode=c.v[metro::Visual];
    if (!full && mode==6) return;
    lcd.fillRect(97,39,138,63,bg);
    const unsigned beat=running && e.bar ? e.beat : 0;
    const auto color=e.kind==metro::Strong ? accent : cyan;
    unsigned phase=0;
    if (running && now>=e.beatAt && e.beatEnd>e.beatAt)
        phase=std::min<uint64_t>(100,(now-e.beatAt)*100/(e.beatEnd-e.beatAt));
    if (mode!=6) {
        if (mode==0) {
            for(unsigned i=0;i<c.length();++i)
                lcd.fillCircle(105+(i*11),62,running && beat==i ? 5 : 3,i==beat && running ? color : rail);
        } else if(mode==1) {
            int swing=(e.bar ? ((e.bar-1)*c.length()+beat)%2 : 0) ? 100-phase : phase;
            int x=running ? 115+swing : 165;
            lcd.drawLine(165,83,x,48,color); lcd.fillCircle(x,48,4,color);
        } else if(mode==2) {
            lcd.drawRect(101,58,129,12,rail);
            if(running) lcd.fillRect(103,60,1+phase*122/100,8,color);
        } else if(mode==3) {
            snprintf(s,sizeof(s),"%02u",beat+1); text(s,148,49,color,3);
        } else if(mode==4) {
            const unsigned v=running && e.bar && now>=e.at && now-e.at<60000 ? c.v[metro::Intensity] : 0;
            lcd.fillRoundRect(107,46,116,36,3,uint16_t(rail+0x0821*v));
        } else {
            for(unsigned i=0;i<c.length();++i) {
                float a=i*6.2831853f/c.length();
                lcd.fillCircle(166+int(23*sinf(a)),63-int(19*cosf(a)),3,i==beat && running ? color : rail);
            }
        }
        snprintf(s,sizeof(s),"%lu:%u %s",(unsigned long)(running ? e.bar : 0),beat+1,
                 running && e.kind==metro::Strong ? "ACC" : running && e.kind==metro::Rest ? "REST" : "");
        text(s,104,91,ink);
    }
    if(full) present(); else region(97,39,138,63);
}
}
