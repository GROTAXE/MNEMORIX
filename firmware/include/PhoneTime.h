#pragma once
#include "Clock.h"
#include <atomic>

namespace mnx {
namespace phone {

enum class Work : uint8_t { Pair, Sync, Remove };
enum class Stage : uint8_t { Off, Starting, Waiting, Auth, Compare, Bonding, Discover, Read, Closing, Fault };
enum class Result : uint8_t { None, Ok, Removed, Cancel, Timeout, Lost, Auth, Missing, Invalid, Zone, Busy, Memory, Storage, Radio, Stop, Jump };
enum class Source : uint8_t { None, Manual, Phone, Ntp, Internal, Estimate };
struct Peer {
    uint8_t type = 0, id[6] = {};
    bool valid() const;
    bool matches(const Peer&) const;
};
struct Preferences {
    uint32_t version = 0x4d540001;
    uint32_t last = 0, lastPhone = 0;
    Peer peer;
    int16_t offset = 0;
    Source source = Source::None;
    uint8_t trusted = 0, removing = 0, automatic = 1, restart = 0, timeout = 1, retry = 0;
    uint8_t fixedZone = 0, ntp = 0;
    bool valid() const;
    unsigned seconds() const;
    void revoke();
};
struct Sample {
    int64_t utc = 0;
    int offset = 0;
    uint32_t at = 0;
};
struct Cts {
    uint8_t current[10] = {}, local[2] = {}, reference[4] = {};
    bool hasLocal = false, hasReference = false;
    Result parse(const Preferences&, Sample&, int64_t referenceUtc = 0) const;
};
struct Retry {
    bool scheduled = false, retried = false;
    uint32_t start = 0, delay = 0;
    void boot(const Preferences&, bool restart, bool retained, uint32_t now);
    void failed(const Preferences&, uint32_t now);
    bool due(uint32_t now) const { return scheduled && now - start >= delay; }
};
const char* status(Result);
const char* phase(Stage);
const char* sourceName(Source);
bool load(Preferences&);
bool save(const Preferences&);
bool install(int64_t utc);
bool retained(int64_t& utc, bool& restart);
void measure(const char* point);

// Single producer (host task). Only consume peer/sample after running becomes false.
struct Radio {
    std::atomic<bool> running{false}, cancel{false}, accept{false};
    std::atomic<Stage> stage{Stage::Off};
    std::atomic<uint32_t> code{0};
    Preferences request;
    Work work = Work::Sync;
    Peer peer;
    Sample sample;
    Result outcome = Result::None;
    int64_t reference = 0;
    bool start(Work, const Preferences&);
};
}
}
