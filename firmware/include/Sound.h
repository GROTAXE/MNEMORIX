#pragma once

#include "FeedbackSettings.h"
#include "TimeControl.h"

namespace mnx {

enum class Cue { Startup, Navigate, Completed, Confirm, Error, LowBattery };
enum class FeedbackCue { Start, Stop };

const char* soundProfileName(SoundProfile profile);
const uint16_t* feedbackTones(SoundProfile profile, FeedbackCue cue);
const char* timeSoundName(TimeSound profile);
const uint16_t* timeSoundTones(TimeSound profile);
uint16_t feedbackDuration(SoundProfile profile, FeedbackCue cue);

class Sound {
public:
    void play(Cue cue);
    void feedback(SoundProfile profile, FeedbackCue cue, uint8_t volume);
    void notification(TimeSound profile, uint8_t volume, bool fade = false);
    bool notifying() const { return active() && timeCue; }
    void tick();
    void cancel();
    bool active() const { return steps != nullptr; }

private:
    const uint16_t* steps = nullptr;
    uint32_t next = 0;
    uint16_t drainMs = 0;
    bool draining = false, overrideVolume = false, timeCue = false;
    uint8_t previousVolume = 0, fadeVolume = 0;
    uint32_t fadeStarted = 0, fadeUpdated = 0;
    void start(const uint16_t* sequence);
    void startFeedback(const uint16_t* sequence, uint8_t volume);
    void finish();
};

}
