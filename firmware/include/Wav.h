#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace mnx {

constexpr uint32_t SampleRate = 16000;
constexpr uint32_t WavHeaderSize = 44;
// The platform's POSIX file offsets are signed.
constexpr uint32_t MaxPcmBytes = 0x7FFFFFD0;

struct WavInfo {
    uint32_t offset = 0;
    uint32_t bytes = 0;
    uint32_t rate = 0;
};

bool encodeWavHeader(uint8_t (&header)[WavHeaderSize], uint32_t bytes, uint32_t rate);
bool writeWavHeader(FILE* file, uint32_t bytes, uint32_t rate = SampleRate);
uint32_t captureHeaderRate(FILE* file);
bool readWav(FILE* file, WavInfo& info, uint8_t* musicChannels = nullptr);
bool supportedRate(uint32_t rate);

}
