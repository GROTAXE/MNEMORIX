#pragma once

#include "Wav.h"
#include "CaptureSettings.h"
#include <cstdint>
#include <atomic>

namespace mnx {

constexpr size_t IdLength = 36;
constexpr size_t PageSize = 4;
constexpr size_t TextMax = 36;

struct ClockStamp {
    char utc[21] = {};
    char zone[7] = "UTC";
    const char* quality = "unknown";
};

struct Note {
    char id[IdLength + 1] = {};
    char title[TextMax + 1] = {};
    char category[TextMax + 1] = {};
    char created[21] = {};
    char zone[7] = "UTC";
    char quality[10] = "unknown";
    char sha[65] = {};
    char originDevice[IdLength + 1] = {};
    char originVersion[24] = {};
    uint32_t bytes = 0;
    uint32_t rate = SampleRate;
    uint32_t size = 0;
    CaptureInfo capture;
    bool hasCaptureInfo = false;
};

struct LibraryPage {
    Note entries[PageSize];
    size_t start = 0;
    size_t count = 0;
    size_t total = 0;
};

struct CardSpace {
    uint64_t capacity = 0;
    uint64_t free = 0;
};

enum class SdIssue : uint8_t {
    None, NoCard, Mount, Directory, WriteTest, Full, Create, Header, Data, Metadata,
    Finalize, Recovery, Conflict
};

const char* sdMessage(SdIssue issue);
const char* sdAction(SdIssue issue);

class Storage {
public:
    bool begin();
    bool remount();
    void handoff() { mounted = directories = writable = false; }
    bool ready() const { return mounted && directories && writable; }
    bool cardMounted() const { return mounted; }
    bool directoriesReady() const { return directories; }
    bool writeTestPassed() const { return writable; }
    SdIssue lastIssue() const { return diagnostic.load(); }
    const char* filesystem() const;
    bool repair();
    bool probe();
    void report(SdIssue issue, const char* operation, const char* path, long result, int error) const;
    void reportCapture(SdIssue issue, const Note& note, const char* operation, long result, int error) const;
    CardSpace space() const;
    const char* deviceId() const { return device; }
    int createCapture(Note& note, const ClockStamp& stamp, StopReason& failure, uint64_t& freeBytes);
    void discardEmptyCapture(const Note& note) const;
    bool stageCapture(const Note& note) const;
    bool publishCapture(Note& note) const;
    FILE* openNote(const char* id, WavInfo& info) const;
    FILE* openPublishedNote(const char* id, Note& note) const;
    size_t locate(const char* wanted, size_t fallback) const;
    LibraryPage page(size_t offset) const;
    bool edit(Note& note) const;
    bool erase(const char* id) const;
    size_t recover(bool full) const;

private:
    bool mounted = false, directories = false, writable = false;
    mutable std::atomic<SdIssue> diagnostic{SdIssue::None};
    char device[IdLength + 1] = {};
    bool readMetadata(Note& note, const char* dir, bool recoverPending = false, bool publishedOnly = false) const;
    bool saveMetadata(const Note& note, const char* dir) const;
    bool measure(Note& note) const;
    bool recoverPart(const char* id) const;
};

bool writeAll(int fd, const void* data, size_t count);
bool syncFile(FILE* file);
bool closeChecked(FILE* file);
bool replaceFile(const char* path, const char* pending, const char* backup);
bool exists(const char* path);

}
