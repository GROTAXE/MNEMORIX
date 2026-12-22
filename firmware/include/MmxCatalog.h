#pragma once

#include <cstdio>
#include <cstdint>
#include <dirent.h>
#include <memory>

namespace mnx {

constexpr unsigned MmxPageSize = 10;
enum class MmxFormat : uint8_t { Wav, Mp3, Aac, M4a, Flac, Ogg, None };
struct MmxTrack {
    char relative[160] = {}, title[64] = {}, artist[31] = {}, album[31] = {};
    uint32_t seconds = 0;
    MmxFormat format = MmxFormat::None;
    bool cover = false;
};
struct MmxMemory {
    char id[37] = {}, title[37] = {}, category[37] = {}, created[21] = {}, timeQuality[10] = {};
    uint32_t rate = 0, seconds = 0;
};

const char* mmxMime(MmxFormat format);
const char* mmxExtension(MmxFormat format);
bool mmxRegular(const char* path, uint32_t* bytes = nullptr);
const char* mmxWebRoot();

class Storage;
class MmxCatalog {
public:
    bool begin(bool memories);
    bool step(const Storage& storage);
    void clear();
    const MmxTrack* musicAt(unsigned index) const;
    const MmxMemory* memoryAt(unsigned index) const;
    unsigned count(bool memories) const { return counts[memories]; }
    bool limited() const { return limit; }
    FILE* openMusic(const MmxTrack& track, uint32_t& bytes) const;
    FILE* openCover(const MmxTrack& track, uint32_t& bytes, const char*& type) const;
private:
    struct Folder { DIR* dir = nullptr; char relative[160] = {}; };
    static constexpr unsigned Capacity = 96, Depth = 5;
    Folder folders[Depth];
    std::unique_ptr<MmxTrack[]> music;
    std::unique_ptr<MmxMemory[]> memories;
    unsigned counts[2] = {}, depth = 0, visited = 0;
    bool includeMemories = false, inMemories = false, limit = false;
    bool coverPath(const MmxTrack& track, char* output, size_t capacity, const char*& type) const;
};

}
