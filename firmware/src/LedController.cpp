#include "LedController.h"
#include <algorithm>
#ifndef MNX_HOST
#include "Hal.h"
#endif

namespace mnx {
namespace {

unsigned flashCount(LedPattern pattern) {
    return static_cast<unsigned>(pattern) - static_cast<unsigned>(LedPattern::Single) + 1;
}

uint32_t blinkPeriod(const LedEventSettings& event) {
    return event.pattern == LedPattern::Fast ? std::max<uint32_t>(2, event.intervalMs / 2) : event.intervalMs;
}

}

bool visibleEvent(const LedEventSettings& event) {
    return event.enabled && event.pattern != LedPattern::Off && dimRgb(ledColor(event), event.brightness);
}

uint32_t ledEventFrame(const LedEventSettings& event, uint32_t elapsed, bool active, bool continuous) {
    if (!visibleEvent(event) || (!active && elapsed >= event.durationMs)) return 0;
    const auto rgb = ledColor(event);
    unsigned brightness = event.brightness;
    if (continuous) return dimRgb(rgb, brightness);
    const auto width = std::max<uint32_t>(1, event.durationMs);
    switch (event.pattern) {
        case LedPattern::Single:
        case LedPattern::Double:
        case LedPattern::Triple: {
            const auto period = std::min<uint32_t>(event.intervalMs, width / flashCount(event.pattern));
            const auto bounded = std::max<uint32_t>(2, period);
            const auto burst = bounded * flashCount(event.pattern);
            const auto position = active ? elapsed % (burst + bounded) : elapsed;
            if (position >= burst || position % bounded >= bounded / 2) return 0;
            break;
        }
        case LedPattern::Slow:
        case LedPattern::Fast: {
            const auto period = blinkPeriod(event);
            if ((!active && elapsed / period >= event.flashes) || elapsed % period >= period / 2) return 0;
            break;
        }
        case LedPattern::Pulse: {
            const auto phase = elapsed % width;
            const auto triangle = std::min(phase, width - phase);
            brightness = brightness * (48 + triangle * 414 / width) / 255;
            break;
        }
        case LedPattern::FadeIn:
            brightness = brightness * (std::min(elapsed, width) + width / 8) / (width + width / 8);
            break;
        case LedPattern::FadeOut:
            brightness = brightness * (width - (active ? elapsed % width : elapsed)) / width;
            break;
        default: break;
    }
    return dimRgb(rgb, brightness);
}

uint32_t indicatorFrame(const LedSettings& settings, LedState state, uint32_t elapsed, bool continuous) {
    switch (state) {
        case LedState::Prepare: return ledEventFrame(settings.start, elapsed, false);
        case LedState::Recording: return ledEventFrame(settings.active, elapsed, true, continuous);
        case LedState::Saved: return ledEventFrame(settings.saved, elapsed, false);
        case LedState::Paused:
            if (visibleEvent(settings.active)) {
                const auto phase = elapsed % 1000;
                return dimRgb(0xffbf40, settings.active.brightness * (35 + std::min(phase, 1000 - phase) * 220 / 500) / 255);
            }
            return 0;
        case LedState::Finalizing: return visibleEvent(settings.active) ? dimRgb(0xffbf40, settings.active.brightness) : 0;
        case LedState::Error: return settings.error && elapsed < 1000 && elapsed % 340 < 170
            ? dimRgb(0xff394f, settings.ambientBrightness) : 0;
        case LedState::Standby: return settings.standby ? dimRgb(0x00e5cc, settings.ambientBrightness / 6) : 0;
        case LedState::Idle: return 0;
    }
    return 0;
}

void LedController::state(LedState next, uint32_t now) {
    if (next != current) { current = next; since = now; last = now - 16; }
}

void LedController::preview(LedEvent event, uint32_t now) {
    previewing = true;
    previewEvent = event;
    previewSince = now;
}

void LedController::signal(const LedEventSettings& event, uint32_t now, RgbOwner owner) {
    if (!visibleEvent(event)) return;
    if (signaling && now - signalSince < signalEvent.durationMs && signalOwner > owner) return;
    signalEvent = event;
    signalSince = now;
    signalOwner = owner;
    signaling = true;
}

void LedController::cancelSignal(RgbOwner owner) {
    if (signalOwner == owner) signaling = false;
}

void LedController::critical(bool active, uint32_t now) {
    if (active == criticalActive) return;
    criticalActive = active;
    criticalSince = now;
    if (active) {
        eventPlayback.stop();
        cancelDecoration();
        signaling = previewing = false;
        reactorLife = 0;
    }
}

bool LedController::animate(RgbOwner owner, const RgbParams& params, const RgbSequence& colors, uint32_t now, bool systemSupply) {
    if (criticalActive || (eventPlayback.frame(now).active && eventOwner > owner)
        || !eventPlayback.start(params, colors, now, false)) return false;
    eventOwner = owner;
    eventSupply = systemSupply;
    return true;
}

void LedController::cancelAnimation(RgbOwner owner) {
    if (eventOwner == owner) eventPlayback.stop();
}

bool LedController::decorate(RgbOwner owner, const RgbParams& params, const RgbSequence& colors, uint32_t now, bool resume) {
    if (criticalActive || !decoration.start(params, colors, now, true)) return false;
    decorativeOwner = owner;
    resumeDecoration = resume;
    interrupted = false;
    return true;
}

void LedController::pauseDecoration(uint32_t now) {
    if (!decoration.frame(now).active || interrupted) return;
    if (decoration.isPaused()) decoration.resume(now);
    else decoration.pause(now);
}

void LedController::serviceDecoration(const LedOutput& selected, uint32_t now) {
    if (!decoration.frame(now).active) { cancelDecoration(); return; }
    if (selected.active && selected.owner > decorativeOwner) {
        if (!resumeDecoration) cancelDecoration();
        else if (!decoration.isPaused()) { decoration.pause(now); interrupted = true; }
    } else if (interrupted) {
        decoration.resume(now);
        interrupted = false;
    }
}

void LedController::submitRealtime(uint32_t rgb, uint32_t now, uint16_t ttlMs) {
    if (criticalActive || rgb > 0xffffff) return;
    reactorRgb = rgb;
    reactorSince = now;
    reactorLife = std::min<uint16_t>(ttlMs, 250);
}

LedOutput LedController::output(const LedSettings& settings, uint32_t now, bool continuous) const {
    LedOutput out;
    if (criticalActive) {
        out.owner = RgbOwner::Critical;
        out.active = true;
        if (settings.error && now - criticalSince < 1800 && (now - criticalSince) % 600 < 250)
            out.rgb = dimRgb(0xff394f, settings.ambientBrightness);
        return out;
    }
    const auto age = now - since;
    const auto timed = [](const LedEventSettings& event, uint32_t elapsed) {
        return visibleEvent(event) && elapsed < event.durationMs;
    };
    const auto offer = [&](RgbOwner owner, uint32_t value, bool supply) {
        if (!out.active || owner >= out.owner) {
            out.owner = owner; out.rgb = value; out.active = true; out.systemSupply = supply;
        }
    };
    switch (current) {
        case LedState::Recording: case LedState::Paused: case LedState::Finalizing:
            offer(RgbOwner::Recording, indicatorFrame(settings, current, age, continuous), visibleEvent(settings.active));
            return out;
        case LedState::Prepare: case LedState::Saved:
            if (timed(current == LedState::Prepare ? settings.start : settings.saved, age))
                offer(RgbOwner::RecordEvent, indicatorFrame(settings, current, age), true);
            break;
        case LedState::Error:
            offer(RgbOwner::Critical, indicatorFrame(settings, current, age), settings.error && age < 1000);
            return out;
        case LedState::Standby:
            if (settings.standby && settings.ambientBrightness) offer(RgbOwner::Ambient, indicatorFrame(settings, current, age), true);
            break;
        case LedState::Idle: break;
    }
    // Preparation and save have exclusive ownership while the recorder is still on screen.
    if (current == LedState::Idle || current == LedState::Standby) {
        const auto decorative = decoration.frame(now);
        if (decorative.active) offer(decorativeOwner, decorative.rgb, false);
        if (previewing && timed(settings.event(previewEvent), now - previewSince))
            offer(RgbOwner::Preview, ledEventFrame(settings.event(previewEvent), now - previewSince, false), true);
        if (reactorLife && now - reactorSince < reactorLife) offer(RgbOwner::Reactor, reactorRgb, false);
        if (signaling && timed(signalEvent, now - signalSince))
            offer(signalOwner, ledEventFrame(signalEvent, now - signalSince, false), true);
    }
    const auto animation = eventPlayback.frame(now);
    const bool recordEvent = current == LedState::Prepare || current == LedState::Saved;
    if (animation.active && (recordEvent ? eventOwner == RgbOwner::RecordEvent : eventOwner != RgbOwner::RecordEvent))
        offer(eventOwner, animation.rgb, eventSupply);
    return out;
}

bool LedController::showing(const LedSettings& settings, uint32_t now) const {
    const auto selected = output(settings, now);
    if (current == LedState::Prepare || current == LedState::Saved || current == LedState::Error) return selected.systemSupply;
    return selected.active;
}

#ifndef MNX_HOST
void LedController::tick(const LedOutput& out, uint32_t now, bool powered) {
    if (!powered) { hadPower = false; return; }
    if (hadPower && previousOwner == out.owner && now - last < 16) return;
    if (!hadPower || out.rgb != color) {
        hadPower = writeRgb(out.rgb);
        if (hadPower) color = out.rgb;
    }
    previousOwner = out.owner;
    last = now;
}

void LedController::powerDown() {
    if (hadPower && color) writeRgb(0);
    hadPower = false;
    color = 0;
}
#endif

}
