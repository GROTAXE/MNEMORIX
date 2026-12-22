#include "Library.h"
#include "Storage.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <strings.h>
#include <sys/stat.h>

#ifndef MNX_SD_MOUNT
#define MNX_SD_MOUNT "/sd"
#endif

namespace mnx {
namespace {
constexpr char Base[] = MNX_SD_MOUNT "/MNEMORIX/MMX";
constexpr char Web[] = MNX_SD_MOUNT "/MNEMORIX/MMX/WEB";
constexpr char Music[] = MNX_SD_MOUNT "/MNEMORIX/MMX/MUSIC";
constexpr char Covers[] = MNX_SD_MOUNT "/MNEMORIX/MMX/COVERS";
constexpr char Recordings[] = MNX_SD_MOUNT "/MNEMORIX/RECORDINGS";
constexpr const char* Extensions[] = {"wav", "mp3", "aac", "m4a", "flac", "ogg"};
constexpr const char* Types[] = {"audio/wav", "audio/mpeg", "audio/aac", "audio/mp4", "audio/flac", "audio/ogg"};

bool join(char* out, size_t capacity, const char* root, const char* tail) {
    return snprintf(out, capacity, "%s/%s", root, tail) < int(capacity);
}

bool directory(const char* path, bool create) {
    struct stat info{};
#ifdef MNX_HOST
    const auto result = lstat(path, &info);
#else
    const auto result = stat(path, &info);
#endif
    if (!result) return S_ISDIR(info.st_mode);
    return create && mkdir(path, 0775) == 0;
}

bool visible(const char* name) {
    if (!name[0] || name[0] == '.') return false;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(name); *p; ++p)
        if (*p < 32 || *p == 127 || *p == '\\' || *p == '/' || *p == ':') return false;
    return true;
}

MmxFormat formatOf(const char* name) {
    const char* dot = strrchr(name, '.');
    if (dot)
        for (unsigned i = 0; i < unsigned(MmxFormat::None); ++i)
            if (!strcasecmp(dot + 1, Extensions[i])) return MmxFormat(i);
    return MmxFormat::None;
}

void label(char* out, size_t capacity, const char* value, size_t max) {
    const auto count = std::min(capacity - 1, strnlen(value, max));
    size_t i = 0;
    for (; i < count; ++i) out[i] = static_cast<unsigned char>(value[i]) < 32 ? ' ' : value[i];
    while (i && out[i - 1] == ' ') --i;
    out[i] = 0;
}

uint32_t le(const uint8_t* v) {
    return uint32_t(v[0]) | uint32_t(v[1]) << 8 | uint32_t(v[2]) << 16 | uint32_t(v[3]) << 24;
}

void musicDetails(FILE* file, uint32_t size, MmxTrack& track) {
    if (track.format == MmxFormat::Mp3 && size >= 128 && fseek(file, -128, SEEK_END) == 0) {
        char tag[128];
        if (fread(tag, 1, sizeof(tag), file) == sizeof(tag) && !memcmp(tag, "TAG", 3)) {
            if (tag[3] && tag[3] != ' ') label(track.title, sizeof(track.title), tag + 3, 30);
            label(track.artist, sizeof(track.artist), tag + 33, 30);
            label(track.album, sizeof(track.album), tag + 63, 30);
        }
    }
    if (track.format != MmxFormat::Wav) return;
    uint8_t header[16];
    if (fread(header, 1, 12, file) != 12 || memcmp(header, "RIFF", 4) || memcmp(header + 8, "WAVE", 4)) return;
    uint32_t rate = 0, data = 0, cursor = 12;
    for (unsigned chunk = 0; chunk < 32 && size - cursor >= 8; ++chunk) {
        if (fseek(file, cursor, SEEK_SET) || fread(header, 1, 8, file) != 8) return;
        const auto length = le(header + 4);
        cursor += 8;
        if (length > size - cursor) return;
        if (!memcmp(header, "fmt ", 4) && length >= 16 && fread(header, 1, 16, file) == 16) rate = le(header + 8);
        if (!memcmp(header, "data", 4)) data = length;
        if (rate && data) { track.seconds = data / rate; return; }
        cursor += length;
        if ((length & 1) && cursor < size) ++cursor;
    }
}
}

bool prepareMusic() { return directory(Base,true) && directory(Music,true); }
void musicMetadata(FILE* f, uint32_t size, MmxTrack& t) { musicDetails(f, size, t); rewind(f); }

void MusicBrowser::close() {
    if (dir) closedir(dir);
    else if (count) strcpy(wanted, name(index));
    dir = nullptr;
    items.reset();
    count = 0;
}

void MusicBrowser::scan() {
    close();
    error = nullptr;
    items.reset(new(std::nothrow) Items);
    if (!items) { error = "Low memory"; return; }
    used = 0;
    if (!root[0]) strcpy(root, Music);
    if (!prepareMusic()) { error = "Music folder unavailable"; return; }
    dir = opendir(root);
    if (!dir && strcmp(root, Music)) {
        strcpy(root, Music);
        dir = opendir(root);
    }
    if (!dir) error = "Music folder unavailable";
}

bool MusicBrowser::tick() {
    if (!dir) return false;
    int n = 0;
    for (; n < 6; ++n) {
        errno = 0;
        auto* e = readdir(dir);
        if (!e) { if (errno) error = "SD read error"; break; }
        if (!visible(e->d_name)) continue;
        const bool sub = e->d_type == DT_DIR;
        if (!sub && (e->d_type != DT_REG || formatOf(e->d_name) > MmxFormat::Mp3)) continue;
        const auto length = strlen(e->d_name) + 1;
        if (strlen(root) + length >= sizeof(root)) { error = "Path too long"; continue; }
        if (count == 128 || used + length > sizeof(items->names)) { error = "Index limit"; break; }
        int at = count++;
        while (at && strcasecmp(name(at - 1), e->d_name) > 0) {
            items->offset[at] = items->offset[at - 1];
            --at;
        }
        items->offset[at] = used | (sub ? 0x8000 : 0);
        memcpy(items->names + used, e->d_name, length);
        used += length;
    }
    if (n == 6) return false;
    closedir(dir);
    dir = nullptr;
    if (index >= count) index = count ? count - 1 : 0;
    for (int i = 0; i < count; ++i) if (!strcmp(wanted, name(i))) index = i;
    wanted[0] = 0;
    return true;
}

void MusicBrowser::path(char (&out)[256]) const { join(out, sizeof(out), root, name(index)); }

bool MusicBrowser::enter() {
    if (!count || dir || !folder(index)) return false;
    strcat(root, "/");
    strcat(root, name(index));
    close();
    wanted[0] = 0;
    index = 0;
    scan();
    return true;
}

bool MusicBrowser::back() {
    close();
    if (!root[0] || !strcmp(root, Music)) return false;
    char* slash = strrchr(root, '/');
    strcpy(wanted, slash + 1);
    *slash = 0;
    index = 0;
    scan();
    return true;
}

bool MusicBrowser::track(int by) {
    for (int i = index + by; i >= 0 && i < count; i += by) {
        if (!folder(i)) { index = i; return true; }
    }
    return false;
}

const char* mmxMime(MmxFormat format) { return format < MmxFormat::None ? Types[unsigned(format)] : "application/octet-stream"; }
const char* mmxExtension(MmxFormat format) { return format < MmxFormat::None ? Extensions[unsigned(format)] : "bin"; }
const char* mmxWebRoot() { return Web; }

bool mmxRegular(const char* path, uint32_t* bytes) {
    struct stat info{};
#ifdef MNX_HOST
    const auto result = lstat(path, &info);
#else
    const auto result = stat(path, &info);
#endif
    if (result || !S_ISREG(info.st_mode) || info.st_size <= 0 || info.st_size > 0x7fffffffL) return false;
    if (bytes) *bytes = info.st_size;
    return true;
}

bool MmxCatalog::begin(bool shareMemories) {
    clear();
    for (const auto* path : {Base, Web, MNX_SD_MOUNT "/MNEMORIX/MMX/WEB/assets", Music,
            Covers, MNX_SD_MOUNT "/MNEMORIX/MMX/PLAYLISTS"})
        if (!directory(path, true)) return false;
    music.reset(new (std::nothrow) MmxTrack[Capacity]);
    if (shareMemories) memories.reset(new (std::nothrow) MmxMemory[Capacity]);
    includeMemories = shareMemories;
    if (!music || (shareMemories && !memories)) return false;
    folders[0].dir = opendir(Music);
    depth = folders[0].dir ? 1 : 0;
    return depth != 0;
}

void MmxCatalog::clear() {
    while (depth) { auto& f = folders[--depth]; closedir(f.dir); f = {}; }
    music.reset();
    memories.reset();
    counts[0] = counts[1] = visited = 0;
    inMemories = includeMemories = limit = false;
}

bool MmxCatalog::step(const Storage& storage) {
    if (!depth) {
        if (inMemories || !includeMemories) return true;
        inMemories = true;
        visited = 0;
        folders[0].dir = opendir(Recordings);
        depth = folders[0].dir ? 1 : 0;
        return !depth;
    }
    auto& folder = folders[depth - 1];
    if (visited >= 2048 || counts[inMemories] >= Capacity) {
        limit = true;
        while (depth) { auto& f = folders[--depth]; closedir(f.dir); f = {}; }
        return false;
    }
    const auto* entry = readdir(folder.dir);
    if (!entry) {
        closedir(folder.dir);
        folder = {};
        --depth;
        return false;
    }
    ++visited;
    if (!visible(entry->d_name)) return false;
    MmxTrack candidate;
    char path[224];
    const auto* root = inMemories ? Recordings : Music;
    const bool joined = folder.relative[0] ? join(candidate.relative, sizeof(candidate.relative), folder.relative, entry->d_name)
        : snprintf(candidate.relative, sizeof(candidate.relative), "%s", entry->d_name) < int(sizeof(candidate.relative));
    if (!joined || !join(path, sizeof(path), root, candidate.relative)) { limit = true; return false; }
    if (!inMemories && directory(path, false)) {
        if (depth == Depth) { limit = true; return false; }
        auto& next = folders[depth];
        if ((next.dir = opendir(path))) {
            strcpy(next.relative, candidate.relative);
            ++depth;
        }
        return false;
    }
    uint32_t size;
    candidate.format = formatOf(entry->d_name);
    if (candidate.format == MmxFormat::None || !mmxRegular(path, &size)) return false;
    if (inMemories) {
        if (candidate.format != MmxFormat::Wav || strlen(entry->d_name) != IdLength + 4) return false;
        candidate.relative[IdLength] = 0;
        Note note;
        auto* file = storage.openPublishedNote(candidate.relative, note);
        if (!file) return false;
        fclose(file);
        auto& item = memories[counts[1]++];
        strcpy(item.id, note.id);
        strcpy(item.title, note.title);
        strcpy(item.category, note.category);
        strcpy(item.created, note.created);
        strcpy(item.timeQuality, note.quality);
        item.rate = note.rate;
        item.seconds = note.bytes / (note.rate * 2);
    } else {
        const auto* dot = strrchr(entry->d_name, '.');
        label(candidate.title, sizeof(candidate.title), entry->d_name, dot - entry->d_name);
        auto* file = fopen(path, "rb");
        if (!file) return false;
        musicDetails(file, size, candidate);
        fclose(file);
        char cover[224];
        const char* type;
        candidate.cover = coverPath(candidate, cover, sizeof(cover), type);
        music[counts[0]++] = candidate;
    }
    return false;
}

const MmxTrack* MmxCatalog::musicAt(unsigned index) const { return index < counts[0] ? &music[index] : nullptr; }
const MmxMemory* MmxCatalog::memoryAt(unsigned index) const { return index < counts[1] ? &memories[index] : nullptr; }

FILE* MmxCatalog::openMusic(const MmxTrack& track, uint32_t& bytes) const {
    char path[224];
    return join(path, sizeof(path), Music, track.relative) && mmxRegular(path, &bytes) ? fopen(path, "rb") : nullptr;
}

bool MmxCatalog::coverPath(const MmxTrack& track, char* path, size_t capacity, const char*& type) const {
    if (!join(path, capacity, Covers, track.relative)) return false;
    auto* extension = strrchr(path, '.');
    if (!extension || capacity - (extension - path) < 5) return false;
    strcpy(extension, ".jpg");
    uint32_t bytes;
    if (mmxRegular(path, &bytes) && bytes <= 1024 * 1024) { type = "image/jpeg"; return true; }
    strcpy(extension, ".png");
    if (mmxRegular(path, &bytes) && bytes <= 1024 * 1024) { type = "image/png"; return true; }
    return false;
}

FILE* MmxCatalog::openCover(const MmxTrack& track, uint32_t& bytes, const char*& type) const {
    char path[224];
    return coverPath(track, path, sizeof(path), type) && mmxRegular(path, &bytes) ? fopen(path, "rb") : nullptr;
}

}
