#include "RgbAnimation.h"

#include <algorithm>

namespace mnx {
namespace {
constexpr uint32_t Palette[] = {0x00e5cc, 0xff318c, 0xffbf40, 0x67f58b, 0xff394f, 0x4389ff, 0xa264ff, 0xffffff, 0x000000, 0xff8129};
constexpr const char* PaletteNames[] = {"Terminal Cyan", "Neon Magenta", "Amber Signal", "CRT Green", "Recording Red",
    "Blue", "Violet", "White", "Off", "Orange"};
unsigned channel(uint32_t rgb, unsigned shift) { return rgb >> shift & 255; }
uint32_t pack(unsigned r, unsigned g, unsigned b) { return r << 16 | g << 8 | b; }
unsigned smooth(unsigned t) { return (t * t * (765 - 2 * t) + 32512) / 65025; }
uint32_t squareGamma(uint32_t rgb) {
    const auto apply = [&](unsigned shift) { const auto v = channel(rgb, shift); return (v * v + 127) / 255; };
    return pack(apply(16), apply(8), apply(0));
}

template <unsigned N> RgbSequence palette(const uint32_t (&colors)[N]) {
    RgbSequence seq;
    seq.count = N;
    std::copy(colors, colors + N, seq.colors);
    return seq;
}
}

bool RgbSequence::insert(unsigned index, uint32_t rgb) {
    if (count >= RgbColorCapacity || index > count || rgb > 0xffffff) return false;
    for (unsigned i = count; i > index; --i) colors[i] = colors[i - 1];
    colors[index] = rgb;
    ++count;
    return true;
}

bool RgbSequence::erase(unsigned index) {
    if (index >= count || count <= 1) return false;
    for (unsigned i = index + 1; i < count; ++i) colors[i - 1] = colors[i];
    --count;
    colors[count] = 0;
    return true;
}

bool RgbSequence::move(unsigned from, unsigned to) {
    if (from >= count || to >= count || from == to) return false;
    const auto color = colors[from];
    erase(from);
    return insert(to, color);
}

RgbStudioSettings::RgbStudioSettings() {
    profiles[unsigned(RgbProfile::Cyber)].stepMs = 400;
    profiles[unsigned(RgbProfile::Crt)].stepMs = 500;
    profiles[unsigned(RgbProfile::Fire)].stepMs = 185;
    profiles[unsigned(RgbProfile::Ocean)].stepMs = 550;
    profiles[unsigned(RgbProfile::Aurora)].stepMs = 600;
    auto& breath = profiles[unsigned(RgbProfile::Breathing)];
    breath.stepMs = breath.transitionMs = 500;
    auto& beacon = profiles[unsigned(RgbProfile::Beacon)];
    beacon.rgb = Palette[2]; beacon.stepMs = 250; beacon.gapMs = 500;
    beacon.transition = RgbTransition::Instant;
}

uint32_t dimRgb(uint32_t rgb, unsigned gain) {
    gain = std::min(gain, 255u);
    return pack(channel(rgb, 16) * gain / 255, channel(rgb, 8) * gain / 255, channel(rgb, 0) * gain / 255);
}

uint32_t blendRgb(uint32_t first, uint32_t second, unsigned position) {
    const auto f = std::min(position, 255u);
    const auto blend = [&](unsigned shift) { return (channel(first, shift) * (255 - f) + channel(second, shift) * f + 127) / 255; };
    return pack(blend(16), blend(8), blend(0));
}

uint32_t hsvRgb(uint16_t hue, uint8_t saturation, uint8_t value) {
    const auto circle = unsigned(hue) * 6;
    const auto position = circle >> 8 & 255;
    const unsigned min = value * (255 - saturation) / 255;
    const unsigned up = min + (value - min) * position / 255;
    const unsigned down = value - (value - min) * position / 255;
    switch (circle >> 16) {
        case 0: return pack(value, up, min);
        case 1: return pack(down, value, min);
        case 2: return pack(min, value, up);
        case 3: return pack(min, down, value);
        case 4: return pack(up, min, value);
        default: return pack(value, min, down);
    }
}

RgbSequence rgbProfileColors(RgbProfile profile, uint32_t base, const RgbSequence& custom) {
    switch (profile) {
        case RgbProfile::Rainbow: {
            RgbSequence seq;
            seq.count = 12;
            for (unsigned i = 0; i < seq.count; ++i) seq.colors[i] = hsvRgb(i * 65536u / seq.count, 255, 255);
            return seq;
        }
        case RgbProfile::Synthwave: return palette({0x8138c0u, 0xff318cu, 0xd360e4u, 0x00e5ccu, 0x4389ffu});
        case RgbProfile::Cyber: return palette({0x001d19u, 0x006961u, 0x00e5ccu, 0x006961u});
        case RgbProfile::Crt: return palette({0x052a13u, 0x1e723du, 0x67f58bu, 0x2ba555u, 0x135e33u});
        case RgbProfile::Fire: return palette({0x65140cu, 0xe7331du, 0xff8a25u, 0xffbf40u, 0xff5d1du, 0xa42713u, 0xff891du});
        case RgbProfile::Ocean: return palette({0x143575u, 0x4389ffu, 0x00e5ccu, 0x65ffe3u, 0x306dccu});
        case RgbProfile::Aurora: return palette({0x135657u, 0x67f58bu, 0x00e5ccu, 0x4389ffu, 0xa264ffu});
        case RgbProfile::Breathing: return palette({dimRgb(base, 12), dimRgb(base, 64), base, dimRgb(base, 64)});
        case RgbProfile::Beacon: return palette({base, 0u, 0u, dimRgb(base, 150), 0u, 0u});
        case RgbProfile::Custom: return custom;
        default: return palette({0u});
    }
}

const char* rgbProfileName(RgbProfile profile) {
    constexpr const char* names[] = {"Rainbow Cycle", "Synthwave", "Cyber Pulse", "CRT Terminal", "Fire Pulse", "Ocean Wave",
        "Aurora", "Breathing Light", "Signal Beacon", "Custom Sequence"};
    return unsigned(profile) < unsigned(RgbProfile::Count) ? names[unsigned(profile)] : "--";
}
const char* rgbPaletteName(unsigned index) { return index < RgbPaletteSize ? PaletteNames[index] : "--"; }
uint32_t rgbPaletteColor(unsigned index) { return index < RgbPaletteSize ? Palette[index] : 0; }
const char* rgbEventName(RgbEvent event) {
    constexpr const char* names[] = {"Device startup", "Device wake", "Enter Power Save", "Record prepare", "Recording saved",
        "Charge started", "Charge completed", "Network connected", "Network disconnected", "Stopwatch start", "Stopwatch stop", "Timer complete", "Alarm triggered"};
    return unsigned(event) < unsigned(RgbEvent::Count) ? names[unsigned(event)] : "--";
}
const char* rgbOwnerName(RgbOwner owner) {
    constexpr const char* names[] = {"System idle", "Ambient", "Preview", "Startup / wake", "Reactor", "Stopwatch", "Network / charge",
        "Alarm / timer", "Recording event", "Recording", "Critical"};
    return unsigned(owner) <= unsigned(RgbOwner::Critical) ? names[unsigned(owner)] : "--";
}

bool RgbPlayback::start(const RgbParams& params, const RgbSequence& colors, uint32_t now, bool infiniteAllowed) {
    if (!params.enabled || !colors.count || colors.count > RgbColorCapacity || !params.maxMs
        || params.maxMs > MaxRgbRuntime || params.stepMs < 50 || params.stepMs > 5000 || params.transitionMs > 5000
        || params.gapMs > 10000 || params.cycles > 100 || !params.brightness || params.brightness > 100
        || unsigned(params.transition) > unsigned(RgbTransition::Breathing) || unsigned(params.direction) > unsigned(RgbDirection::PingPong)
        || unsigned(params.end) > unsigned(RgbEnd::Hold) || (!params.cycles && !infiniteAllowed)) return false;
    for (unsigned i = 0; i < colors.count; ++i) if (colors.colors[i] > 0xffffff) return false;
    options = params;
    sequence = colors;
    started = cursorAt = now;
    accumulated = 0;
    paused = false;
    running = true;
    return true;
}

void RgbPlayback::pause(uint32_t now) {
    if (!running || paused) return;
    accumulated += now - cursorAt;
    paused = true;
}
void RgbPlayback::resume(uint32_t now) {
    if (!paused) return;
    cursorAt = now;
    paused = false;
}

unsigned RgbPlayback::colorIndex(unsigned step) const {
    const unsigned count = sequence.count;
    if (options.direction == RgbDirection::Reverse) return count - 1 - step;
    if (options.direction == RgbDirection::PingPong && step >= count) return 2 * (count - 1) - step;
    return step;
}

RgbFrame RgbPlayback::frame(uint32_t now) const {
    RgbFrame result;
    if (!running || now - started >= options.maxMs) return result;
    const uint32_t count = sequence.count;
    const uint32_t steps = options.direction == RgbDirection::PingPong ? 2 * count - 1 : count;
    const uint32_t body = steps * options.stepMs, period = body + options.gapMs;
    const uint32_t elapsed = accumulated + (paused ? 0 : now - cursorAt);
    const uint32_t end = options.cycles ? period * options.cycles - options.gapMs : UINT32_MAX;
    const auto brightness = [&](uint32_t color) {
        return dimRgb(options.gamma ? squareGamma(color) : color, (unsigned(options.brightness) * 255 + 50) / 100);
    };
    if (elapsed >= end) {
        result.loop = options.cycles;
        result.progress = 100;
        if (options.end == RgbEnd::Restore || elapsed - end >= RgbFinalHoldMs) return result;
        result.active = true;
        if (options.end == RgbEnd::Hold) {
            const auto finalIndex = options.direction == RgbDirection::PingPong ? 0 : colorIndex(steps - 1);
            result.rgb = brightness(sequence.colors[finalIndex]);
        }
        return result;
    }
    const auto cycle = elapsed / period, phase = elapsed % period;
    result.active = true;
    result.loop = std::min(cycle + 1, 65535u);
    result.progress = options.cycles ? elapsed * 100 / end : phase * 100 / period;
    if (phase >= body) return result;
    const auto step = phase / options.stepMs, at = phase % options.stepMs;
    const bool last = step + 1 == steps;
    const auto from = sequence.colors[colorIndex(step)];
    const uint16_t fade = std::min(options.transitionMs, options.stepMs);
    const bool closing = last && options.cycles && cycle + 1 == options.cycles && options.direction != RgbDirection::PingPong;
    uint32_t rgb = from;
    if (options.transition != RgbTransition::Instant && fade && at >= options.stepMs - fade && !closing) {
        const auto ratio = (at + fade - options.stepMs) * 255u / fade;
        const auto to = sequence.colors[colorIndex((step + 1) % steps)];
        rgb = blendRgb(from, to, options.transition == RgbTransition::Linear ? ratio : smooth(ratio));
    }
    if (options.transition == RgbTransition::Breathing) {
        const unsigned triangle = std::min(phase, body - phase) * 510u / body;
        rgb = dimRgb(rgb, 42 + smooth(triangle) * 213 / 255);
    }
    result.rgb = brightness(rgb);
    return result;
}

}
