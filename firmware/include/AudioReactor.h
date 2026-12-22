#pragma once
#include <cstdint>

namespace mnx {
namespace reactor {
constexpr unsigned Rate = 16000, Samples = 512, Width = 228;
enum Field : uint8_t {
    Visual, Light, Output, Sensitivity, Gain, Auto, Gate, Smoothing, Resolution, Bands, Decay, Beat, Interval,
    Theme, Fps, Grid, Brightness, Persistence, LedLevel, Speed, Mapping, Solo, Flash, Release,
    Low, Bass, LowMid, Mid, Upper, High, Cut1, Cut2, Cut3, Cut4, Cut5, Resume, Timeout, Count
};
struct Option {
    const char* key;
    const char* title;
    uint8_t min, max, initial, step;
};
inline const Option& option(unsigned index) {
    static constexpr Option fields[] = {
        {"visual","Visualizer",0,5,0,1}, {"light","Music Reactive LED",0,5,0,1},
        {"output","Output mode",0,2,0,1}, {"sensitivity","Sensitivity",5,100,65,5},
        {"gain","Manual gain",1,16,2,1}, {"auto","Auto gain",0,1,1,1},
        {"gate","Noise gate",0,100,4,1}, {"smooth","Smoothing",0,95,55,5},
        {"fft","FFT resolution",0,1,1,1}, {"bands","Spectrum bands",0,2,2,1},
        {"decay","Peak decay",1,20,5,1}, {"beat","Beat sensitivity",5,100,50,5},
        {"interval","Onset interval",4,15,4,1},
        {"theme","Color theme",0,3,0,1}, {"fps","Refresh rate",10,30,25,5},
        {"grid","CRT grid",0,1,1,1}, {"brightness","LCD brightness",10,100,55,5},
        {"persistence","Wave persistence",0,1,0,1},
        {"led","LED brightness",0,100,20,5}, {"speed","Reaction speed",5,100,65,5},
        {"mapping","Color mapping",0,2,0,1}, {"solo","Selected band",0,5,1,1},
        {"flash","Flash duration",1,6,3,1}, {"release","Decay speed",5,100,30,5},
        {"low","Low",0,9,4,1}, {"bass","Bass",0,9,9,1}, {"low_mid","Low mids",0,9,2,1},
        {"mid","Mids",0,9,3,1}, {"upper","Upper mids",0,9,0,1}, {"high","High",0,9,6,1},
        {"cut1","Low edge",2,4,3,1}, {"cut2","Bass edge",5,10,7,1}, {"cut3","Low mid edge",11,24,16,1},
        {"cut4","Mid edge",25,70,48,1}, {"cut5","Upper edge",71,220,120,1},
        {"resume","Resume after save",0,1,0,1}, {"timeout","Idle limit",1,15,5,1}
    };
    static_assert(sizeof(fields)/sizeof(fields[0]) == Count, "Missing reactor preference");
    return fields[index];
}
struct Settings {
    uint8_t data[Count];
    Settings() { for (unsigned i=0; i<Count; ++i) data[i] = option(i).initial; }
    uint8_t operator[](unsigned i) const { return data[i]; }
    void adjust(unsigned i, int direction) {
        const auto& f = option(i);
        const int n = data[i] + direction * f.step;
        data[i] = n < f.min ? f.max : n > f.max ? f.min : n;
    }
};

struct Analysis {
    int16_t pcm[Samples];
    int8_t wave[Width], previous[Width];
    unsigned peak, rms, envelope, autoPeak, beats, beatAt, hz;
    static constexpr unsigned History = 56;
    int16_t imaginary[Samples];
    uint8_t bars[32], hold[32], history[History][32];
    unsigned cursor, floors, ledEnvelope, meterPeak;
    uint32_t rgb, lastColor;
    void spectrum(const Settings& prefs, int mean, int multiplier, unsigned* strength);
    void reset();
    void process(const Settings& prefs, uint32_t now);
};
}
}
