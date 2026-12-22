#pragma once

#include "FeedbackSettings.h"
#include "RgbAnimation.h"

namespace mnx {

enum class LedState { Idle, Standby, Prepare, Recording, Paused, Finalizing, Saved, Error };

struct LedOutput {
    uint32_t rgb = 0;
    RgbOwner owner = RgbOwner::Idle;
    bool active = false;
    bool systemSupply = false;
};

bool visibleEvent(const LedEventSettings& settings);
uint32_t ledEventFrame(const LedEventSettings& settings, uint32_t elapsedMs, bool active, bool continuous = false);
uint32_t indicatorFrame(const LedSettings& settings, LedState state, uint32_t elapsedMs, bool continuous = false);

class LedController {
public:
    void state(LedState next, uint32_t now);
    void preview(LedEvent event, uint32_t now);
    void signal(const LedEventSettings& event, uint32_t now, RgbOwner owner = RgbOwner::Stopwatch);
    void cancelSignal(RgbOwner owner = RgbOwner::Stopwatch);
    void critical(bool active, uint32_t now);
    bool animate(RgbOwner owner, const RgbParams& params, const RgbSequence& colors, uint32_t now, bool systemSupply = false);
    void cancelAnimation(RgbOwner owner);
    bool decorate(RgbOwner owner, const RgbParams& params, const RgbSequence& colors, uint32_t now, bool resume);
    void cancelDecoration() { decoration.stop(); interrupted = false; }
    RgbFrame decorationFrame(uint32_t now) const { return decoration.frame(now); }
    void pauseDecoration(uint32_t now);
    bool decorationPaused() const { return decoration.isPaused(); }
    RgbOwner decorationSource() const { return decorativeOwner; }
    void serviceDecoration(const LedOutput& current, uint32_t now);
    void cancelRealtime() { reactorLife = 0; reactorRgb = 0; }
    void submitRealtime(uint32_t rgb, uint32_t now, uint16_t ttlMs);
    LedOutput output(const LedSettings& settings, uint32_t now, bool continuous = false) const;
    void cancelPreview() { previewing = false; }
    void tick(const LedOutput& output, uint32_t now, bool powered);
    void powerDown();
    bool showing(const LedSettings& settings, uint32_t now) const;
    bool visible() const { return hadPower && color != 0; }

private:
    LedState current = LedState::Idle;
    uint32_t since = 0, last = 0, color = 0, previewSince = 0;
    bool hadPower = false, previewing = false;
    RgbOwner previousOwner = RgbOwner::Idle;
    LedEvent previewEvent = LedEvent::Start;
    LedEventSettings signalEvent{};
    uint32_t signalSince = 0;
    RgbOwner signalOwner = RgbOwner::Stopwatch;
    bool signaling = false;
    RgbPlayback eventPlayback, decoration;
    RgbOwner eventOwner = RgbOwner::Idle, decorativeOwner = RgbOwner::Idle;
    bool eventSupply = false, resumeDecoration = false, interrupted = false;
    bool criticalActive = false;
    uint32_t criticalSince = 0, reactorRgb = 0, reactorSince = 0;
    uint16_t reactorLife = 0;
};

}
