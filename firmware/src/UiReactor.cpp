#include "Ui.h"
#include <cmath>

namespace mnx {
namespace {
constexpr uint16_t neon = 0x0739, lime = 0x67b1, rose = 0xf991, amber = 0xfde8;
constexpr uint16_t gray = 0x8455, gridInk = 0x1986, white = 0xe75e, red = 0xf9ca;
constexpr uint16_t inks[][4] = {
    {neon,lime,amber,rose}, {lime,neon,white,amber}, {rose,0xa33f,neon,white}, {amber,0xfc08,red,white}
};
uint16_t intensity(const uint16_t* ink, unsigned level) {
    return ink[level>215 ? 3 : level>160 ? 2 : level>100 ? 1 : 0];
}
}

void Ui::reactorView(const reactor::Analysis& a, const reactor::Settings& p, bool ledOnly, bool full, bool limited) {
    auto& frame = *target;
    using namespace reactor;
    const auto* ink = inks[p[Theme]];
    clear();
    const int topY = full ? 11 : 18, bottom = full ? 123 : 116;
    if (full) {
        text("MIC LIVE / NOT RECORDING",5,1,lime);
        right("DEL Exit",235,1,gray);
    } else {
        text("MNX AUDIO REACTOR", 5, 5, ink[0]);
        right("MIC LIVE", 235, 5, lime);
        frame.drawFastHLine(4,16,232,gridInk);
    }
    if (ledOnly) {
        centered("LED ONLY",55,ink[0],2);
        centered("ENTER  STOP",83,gray);
    } else {
        if (p[Grid]) {
            for (int x=20; x<240; x+=20) frame.drawFastVLine(x,topY,bottom-topY+1,gridInk);
            for (int y=27; y<115; y+=20) frame.drawFastHLine(5,y,230,gridInk);
        }
        const int count = 8 << p[Bands];
        switch (p[Visual]) {
            case 0: {
                for (int x=6; x<234; x+=8) frame.drawFastHLine(x,67,3,0x336d);
                const int scale = full ? 55 : 46;
                if (p[Persistence]) {
                    for (int i=1; i<int(Width); ++i)
                        frame.drawLine(i+5,67-a.previous[i-1]*scale/46,i+6,67-a.previous[i]*scale/46,0x1266);
                }
                for (int i=1; i<int(Width); ++i) {
                    const int y = 67-a.wave[i-1]*scale/46, next = 67-a.wave[i]*scale/46;
                    frame.drawLine(i+5,y+1,i+6,next+1,0x1ac8);
                    frame.drawLine(i+5,y,i+6,next,ink[1]);
                }
                break;
            }
            case 1: {
                const int step=224/count, cells=(bottom-topY-10)/5;
                for (int b=0; b<count; ++b) {
                    const int x=9+b*step;
                    for (int i=0; i<(a.bars[b]*cells+254)/255; ++i)
                        frame.fillRect(x,bottom-13-i*5,step-2,4,intensity(ink,(i+1)*255/cells));
                    if (a.hold[b]) frame.drawFastHLine(x,bottom-10-5*((a.hold[b]*cells+254)/255),step-2,white);
                }
                text("LOW",8,bottom-7,gray);
                right("HIGH",232,bottom-7,gray);
                break;
            }
            case 2: {
                const int radius=full ? 55 : 48;
                frame.fillCircle(120,67,19,0x10c5);
                frame.drawCircle(120,67,19,ink[3]);
                centered("MNX",63,ink[0]);
                for (int i=0; i<count*2; ++i) {
                    const float t=3.14159265f*i/count;
                    const float x=sinf(t), y=-cosf(t);
                    const int b = i<count ? i : count*2-i-1;
                    const int r=22+(radius-22)*a.bars[b]/255;
                    const auto color=ink[i%3==0 ? 3 : 0];
                    for (int j=0; j<2; ++j)
                        frame.drawLine(120+int(21*x)+j,67+int(21*y),120+int(r*x)+j,67+int(r*y),color);
                }
                break;
            }
            case 3: {
                const int radius=bottom-topY-8, pivot=bottom-5;
                for (int i=0; i<=28; ++i) {
                    const float t=2.3f*i/28-1.15f;
                    const auto color=i<18 ? lime : i<25 ? amber : red;
                    for (int j=0; j<3; ++j)
                        frame.drawLine(119+int((radius-10)*sinf(t))+j,pivot-int((radius-10)*cosf(t)),
                            119+int(radius*sinf(t))+j,pivot-int(radius*cosf(t)),color);
                }
                for (int i=0; i<=280; ++i) {
                    const float t=2.3f*i/280-1.15f;
                    frame.drawLine(120+int((radius-23)*sinf(t)),pivot-int((radius-23)*cosf(t)),
                                   120+int((radius-14)*sinf(t)),pivot-int((radius-14)*cosf(t)),0x320a);
                }
                centered("VU",pivot-36,ink[0],2);
                const float t=2.3f*a.envelope/255-1.15f;
                for (int j=0; j<2; ++j)
                    frame.drawLine(120+j,pivot,120+j+int((radius-12)*sinf(t)),pivot-int((radius-12)*cosf(t)),white);
                frame.fillCircle(120,pivot,5,ink[0]);
                break;
            }
            case 4: {
                for (int row=0; row<2; ++row) {
                    const int y=topY+7+row*(bottom-topY)/2;
                    text(row ? "RMS" : "PEAK",9,y,ink[row]);
                    char label[15];
                    snprintf(label,sizeof(label),"%u",row ? a.rms : a.peak);
                    right(label,231,y,white);
                    const auto level=row ? a.envelope : a.meterPeak;
                    for (int i=0; i<32; ++i) {
                        auto color=i<21 ? lime : i<27 ? amber : red;
                        frame.fillRect(9+i*7,y+13,5,18,level*32>unsigned(i*255) ? color : gridInk);
                    }
                }
                break;
            }
            case 5: {
                for (unsigned x=0; x<a.History; ++x) {
                    const auto* column=a.history[(a.cursor+x)%a.History];
                    for (int b=0; b<count; ++b) {
                        const int y=bottom+1-(b+1)*(bottom-topY+1)/count;
                        const int h=bottom+1-b*(bottom-topY+1)/count-y;
                        const auto v=column[b];
                        if (v>4) frame.fillRect(8+x*4,y,4,h,v<30 ? gridInk : v<70 ? 0x2310 : intensity(ink,v));
                    }
                }
                break;
            }
        }
    }
    if (!full) {
        char info[35];
        snprintf(info,sizeof(info),"SENS %u%% / NOT RECORDING",unsigned(p[Sensitivity]));
        footer(limited ? "LCD ONLY / NOT RECORDING" : info,"DEL Exit");
    } else centered(limited ? "LED LIMITED / DISPLAY ONLY" : "ENTER Stop   SPACE Normal",126,gray);
    present();
}
}
