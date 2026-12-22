#include "AudioReactor.h"
#include "RgbAnimation.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace mnx {
namespace reactor {

void Analysis::reset() { memset(this, 0, sizeof(*this)); }

namespace {
// In-place radix-2 transform. The previous PCM frame belongs to the analysis
// engine until the next HAL submission. Scale each butterfly to keep Q15 range.
constexpr float Tau = 6.28318530718f;
int16_t clampSample(int v) { return std::max(-32767, std::min(32767, v)); }
void rotate(float& x, float& y, float c, float s) {
    const float next = x*c - y*s;
    y = x*s + y*c;
    x = next;
}
unsigned follow(unsigned old, unsigned target, unsigned speed) {
    const int d = int(target) - int(old);
    const int delta = (std::abs(d)*int(speed)+99)/100;
    return d < 0 ? old - delta : old + delta;
}
}

void Analysis::spectrum(const Settings& p, int mean, int multiplier, unsigned* strength) {
    const unsigned n = 256u << p[Resolution];
    const unsigned count = 8u << p[Bands];
    hz = 0;
    for (unsigned i=0; i<count; ++i) {
        bars[i] = 0;
        hold[i] = hold[i] > p[Decay] ? hold[i]-p[Decay] : 0;
    }
    if (!multiplier) return;
    const float c = cosf(Tau/(n-1)), s = sinf(Tau/(n-1));
    float x=1, y=0;
    for (unsigned i=0; i<n; ++i) {
        const int v = (int(pcm[i]) - mean)*multiplier / 64;
        pcm[i] = clampSample(int(float(v)*(0.5f-0.5f*x))); // Hann
        imaginary[i] = 0;
        rotate(x,y,c,s);
    }
    for (unsigned i=1,j=0; i<n; ++i) {
        unsigned bit = n/2;
        for (; j & bit; bit>>=1) j ^= bit;
        j |= bit;
        if (i<j) std::swap(pcm[i],pcm[j]);
    }
    for (unsigned size=2; size<=n; size*=2) {
        const float cosine = cosf(Tau/size), sine = -sinf(Tau/size);
        for (unsigned base=0; base<n; base+=size) {
            x=1; y=0;
            for (unsigned i=base; i<base+size/2; ++i) {
                const unsigned k = i+size/2;
                const int re = int(x*pcm[k]-y*imaginary[k]), im = int(y*pcm[k]+x*imaginary[k]);
                pcm[k] = clampSample((pcm[i]-re)/2);
                imaginary[k] = clampSample((imaginary[i]-im)/2);
                pcm[i] = clampSample((pcm[i]+re)/2);
                imaginary[i] = clampSample((imaginary[i]+im)/2);
                rotate(x,y,cosine,sine);
            }
        }
    }
    unsigned best = 0, zone = 0, bin = 1;
    for (unsigned b=0; b<count; ++b) {
        // At least one real bin per column, with wider groups towards Nyquist.
        const unsigned end = 2+b + (n/2-1-count)*(b+1)*(b+1)/(count*count);
        unsigned largest = 0;
        for (; bin<end; ++bin) {
            const unsigned freq = (bin*Rate+n/2)/n;
            while (zone<5 && freq >= 25u*p[Cut1+zone]) ++zone;
            const unsigned mag = unsigned(pcm[bin]*pcm[bin]) + unsigned(imaginary[bin]*imaginary[bin]);
            if (mag > best) { best = mag; hz = freq; }
            strength[zone] = std::max(strength[zone],mag);
            largest = std::max(largest,mag);
        }
        bars[b] = std::min(255u,unsigned(3.35f*sqrtf(sqrtf(float(largest)))));
        hold[b] = std::max(hold[b],bars[b]);
    }
    for (int i=0; i<6; ++i) strength[i] = std::min(255u,unsigned(sqrtf(float(strength[i])) / 24));
}

void Analysis::process(const Settings& p, uint32_t now) {
    int sum = 0;
    for (auto x : pcm) sum += x;
    const int mean = sum / int(Samples);
    uint64_t squares = 0;
    peak = 0;
    for (auto x : pcm) {
        const unsigned a = std::abs(int(x) - mean);
        peak = std::max(peak, a);
        squares += uint64_t(a) * a;
    }
    rms = unsigned(sqrtf(float(squares / Samples)));
    const bool audible = rms > unsigned(p[Gate]) * 16;
    autoPeak = std::max(peak, autoPeak * 97 / 100);
    const unsigned gain = p[Auto] ? std::max(1u, std::min(16u, 24576 / std::max(1u, autoPeak)))
                                  : unsigned(p[Gain]);
    const int multiplier = audible ? int(gain * p[Sensitivity]) : 0;
    const unsigned level = std::min(255u, rms * multiplier / 8192);
    meterPeak = std::max(std::min(255u, peak * multiplier / 8192), meterPeak > p[Decay] ? meterPeak - p[Decay] : 0u);
    if (p[Persistence]) memcpy(previous,wave,sizeof(wave));
    envelope = (envelope * p[Smoothing] + level * (100 - p[Smoothing])) / 100;
    for (unsigned x=0; x<Width; ++x) {
        const int v = (int(pcm[x*Samples/Width]) - mean) * multiplier / 45056;
        wave[x] = std::max(-46, std::min(46, v));
    }
    const unsigned energy = audible ? rms : 0;
    if (energy > 80 && energy * 100 > floors * (285-p[Beat]*3/2)
        && (!beats || now-beatAt >= 100u*p[Interval])) {
        beatAt = now;
        ++beats;
    }
    floors = energy > floors ? (floors+energy)/2 : (floors*7+energy)/8;

    unsigned strength[6] = {};
    spectrum(p,mean,multiplier,strength);
    if (p[Visual] == 5) {
        memcpy(history[cursor],bars,32);
        cursor = (cursor+1)%History;
    }
    unsigned zone = 0, sumWeight = 0;
    uint32_t mix = 0;
    for (unsigned i=0; i<6; ++i) {
        if (strength[i] > strength[zone]) zone = i;
        if (strength[i]) {
            sumWeight += strength[i];
            mix = blendRgb(mix,rgbPaletteColor(p[Low+i]),strength[i]*255/sumWeight);
        }
    }
    if (p[Mapping] == 2) zone = p[Solo];
    uint32_t color = p[Mapping] == 1 ? mix : rgbPaletteColor(p[Low+zone]);
    unsigned target = p[Mapping] == 2 ? strength[zone] : level;
    switch (p[Light]) {
        case 1: target = beats && now-beatAt < p[Flash]*50u ? 255 : 0; break;
        case 2: target = strength[1]; color = rgbPaletteColor(p[Bass]); break;
        case 3: target = strength[zone]; break;
        case 4: color = hsvRgb(uint16_t(beats * 10753),235,255); break;
        case 5: target = envelope; break;
        default: break;
    }
    // Preserve the last hue during a quiet tail, including a beat flash.
    if (!sumWeight && p[Light]!=4) color=lastColor;
    else lastColor=color;
    const unsigned speed = target > ledEnvelope ? p[Speed] : p[Release];
    ledEnvelope = follow(ledEnvelope, target, p[Light] == 5 ? (speed+4)/5 : speed);
    rgb = dimRgb(color, ledEnvelope*p[LedLevel]/100);
}
}
}
