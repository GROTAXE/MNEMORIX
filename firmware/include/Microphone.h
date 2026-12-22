#pragma once
#include <cstddef>
#include <cstdint>

namespace mnx {
enum class MicOwner : uint8_t { None, Recorder, Reactor };
bool acquireMic(MicOwner next, uint32_t rate);
bool queueMic(MicOwner who, int16_t* samples, size_t count);
bool micPending();
void releaseMic(MicOwner who);
}
