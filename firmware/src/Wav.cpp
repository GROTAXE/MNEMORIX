#include "Wav.h"

#include <cstring>

namespace mnx {
namespace {

uint32_t le(const uint8_t* bytes, size_t count) {
    uint32_t value = 0;
    for (size_t i = 0; i < count; ++i) value |= uint32_t(bytes[i]) << (8 * i);
    return value;
}

void put(uint8_t* bytes, uint32_t value, size_t count) {
    for (size_t i = 0; i < count; ++i) bytes[i] = value >> (8 * i);
}

}

bool supportedRate(uint32_t rate) {
    return rate == 8000 || rate == SampleRate || rate == 24000;
}

bool encodeWavHeader(uint8_t (&header)[WavHeaderSize], uint32_t bytes, uint32_t rate) {
    if (!supportedRate(rate) || bytes > MaxPcmBytes || bytes % 2) return false;
    memcpy(header, "RIFF", 4);
    put(header + 4, bytes + 36, 4);
    memcpy(header + 8, "WAVEfmt ", 8);
    put(header + 16, 16, 4);
    put(header + 20, 1, 2);
    put(header + 22, 1, 2);
    put(header + 24, rate, 4);
    put(header + 28, rate * 2, 4);
    put(header + 32, 2, 2);
    put(header + 34, 16, 2);
    memcpy(header + 36, "data", 4);
    put(header + 40, bytes, 4);
    return true;
}

bool writeWavHeader(FILE* file, uint32_t bytes, uint32_t rate) {
    uint8_t header[WavHeaderSize];
    return encodeWavHeader(header, bytes, rate) && fseek(file, 0, SEEK_SET) == 0
        && fwrite(header, 1, sizeof(header), file) == sizeof(header);
}

uint32_t captureHeaderRate(FILE* file) {
    uint8_t header[WavHeaderSize];
    if (fseek(file, 0, SEEK_SET) != 0 || fread(header, 1, sizeof(header), file) != sizeof(header)
        || memcmp(header, "RIFF", 4) || memcmp(header + 8, "WAVEfmt ", 8) || memcmp(header + 36, "data", 4)
        || le(header + 16, 4) != 16 || le(header + 20, 2) != 1 || le(header + 22, 2) != 1
        || le(header + 32, 2) != 2 || le(header + 34, 2) != 16) return 0;
    const auto rate = le(header + 24, 4);
    return supportedRate(rate) && le(header + 28, 4) == rate * 2 ? rate : 0;
}

bool readWav(FILE* file, WavInfo& info, uint8_t* musicChannels) {
    if (fseek(file, 0, SEEK_END) != 0) return false;
    const long length = ftell(file);
    if (length < static_cast<long>(WavHeaderSize) || fseek(file, 0, SEEK_SET) != 0) return false;
    uint8_t header[12];
    if (fread(header, 1, sizeof(header), file) != sizeof(header)
        || memcmp(header, "RIFF", 4) || memcmp(header + 8, "WAVE", 4)) return false;
    const uint64_t end = uint64_t(le(header + 4, 4)) + 8;
    if (end > uint64_t(length) || end > uint64_t(MaxPcmBytes) + WavHeaderSize) return false;

    uint32_t rate = 0, dataOffset = 0, dataBytes = 0;
    uint32_t channels = 1, chunks = 0;
    uint32_t pos = 12;
    for (; uint64_t(pos) + 8 <= end;) {
        if (musicChannels && ++chunks > 128) return false;
        uint8_t chunk[8];
        if (fseek(file, pos, SEEK_SET) != 0 || fread(chunk, 1, sizeof(chunk), file) != sizeof(chunk))
            return false;
        const uint32_t size = le(chunk + 4, 4);
        const uint32_t start = pos + 8;
        const uint64_t next = uint64_t(start) + size + (size & 1);
        if (next > end) return false;

        if (!memcmp(chunk, "fmt ", 4)) {
            uint8_t fmt[16];
            if (rate || size < sizeof(fmt) || fread(fmt, 1, sizeof(fmt), file) != sizeof(fmt))
                return false;
            rate = le(fmt + 4, 4);
            channels = le(fmt + 2, 2);
            if (le(fmt, 2) != 1 || (musicChannels ? (channels < 1 || channels > 2 || rate < 8000 || rate > 48000)
                : (channels != 1 || !supportedRate(rate)))
                || le(fmt + 8, 4) != rate * 2 * channels || le(fmt + 12, 2) != 2 * channels || le(fmt + 14, 2) != 16)
                return false;
        }
        if (!memcmp(chunk, "data", 4)) {
            if (dataOffset || !size || size % 2) return false;
            dataOffset = start;
            dataBytes = size;
        }
        pos = next;
    }
    if (pos != end || !rate || !dataOffset || fseek(file, dataOffset, SEEK_SET) != 0) return false;
    info.offset = dataOffset;
    if (dataBytes % (channels * 2)) return false;
    if (musicChannels) *musicChannels = channels;
    info.bytes = dataBytes / channels;
    info.rate = rate;
    return true;
}

}
