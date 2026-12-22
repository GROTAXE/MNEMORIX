#include "Hal.h"
#include <atomic>

namespace mnx {
namespace {
std::atomic<MicOwner> owner{MicOwner::None};

// In M5Unified 0.2.13 isRecording() hides queued slots until the worker
// starts. Read both actual lengths, including the enqueue-to-start window.
// Only discard descriptors after end() has joined the SDK task.
struct MicSlots : m5::Mic_Class {
    static bool busy(m5::Mic_Class& mic) {
        const volatile auto& slots = mic.*(&MicSlots::_rec_info);
        return slots[0].length || slots[1].length;
    }
    static void clear(m5::Mic_Class& mic) {
        for (auto& slot : mic.*(&MicSlots::_rec_info)) slot = {};
    }
};
}

bool acquireMic(MicOwner next, uint32_t rate) {
    auto expected = MicOwner::None;
    if (next == expected || !owner.compare_exchange_strong(expected, next)) return false;
    auto& mic = M5Cardputer.Mic;
    auto config = mic.config();
    config.task_pinned_core = 0;
    config.task_priority = 4;
    config.sample_rate = rate;
    // Keep the SPM1423 PDM clock at or above 1 MHz for 8 kHz notes.
    config.over_sampling = config.pin_bck < 0 && rate == 8000 ? 2 : 1;
    mic.config(config);
    if (mic.begin()) return true;
    releaseMic(next);
    return false;
}

bool queueMic(MicOwner who, int16_t* samples, size_t count) {
    return who != MicOwner::None && owner.load() == who && M5Cardputer.Mic.record(samples, count);
}

bool micPending() { return MicSlots::busy(M5Cardputer.Mic); }

void releaseMic(MicOwner who) {
    if (who == MicOwner::None || owner.load() != who) return;
    M5Cardputer.Mic.end();
    MicSlots::clear(M5Cardputer.Mic);
    owner.store(MicOwner::None);
}
}
