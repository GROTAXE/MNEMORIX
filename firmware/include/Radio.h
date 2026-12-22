#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace mnx { namespace radio {
constexpr size_t UrlSize=257, TitleSize=73, PageSize=6, SavedSize=8;
struct Station {
    char id[37]={}, name[49]={}, url[UrlSize]={}, country[24]={}, genre[32]={};
    uint16_t bitrate=0;
};
struct Url {
    char host[121]={};
    char path[UrlSize]={};
    uint16_t port=443;
    bool tls=true;
};
bool parseUrl(const char*, Url&);
bool redirect(const char* from, const char* link, char (&out)[UrlSize], bool allowHttp);
bool publicAddress(uint32_t address);
bool chunkSize(const char*, unsigned&);
bool uuid(const char*);
void label(char* out, size_t capacity, const char* in);
bool playlist(char* text, const char* url, char (&out)[UrlSize], bool allowHttp);
bool searchUrl(const char* host, unsigned filter, const char* term, unsigned offset, char (&out)[UrlSize]);
bool directoryRecord(const char* json, Station& station, bool allowHttp);

struct Ring {
    static constexpr unsigned Capacity=8192;
    uint8_t bytes[Capacity];
    std::atomic<uint32_t> head{0}, tail{0};
    unsigned size() const { return head.load(std::memory_order_acquire)-tail.load(std::memory_order_acquire); }
    size_t read(uint8_t* out,size_t count) {
        const auto t=tail.load(std::memory_order_relaxed), available=head.load(std::memory_order_acquire)-t;
        if (count>available) count=available;
        auto first=Capacity-(t&(Capacity-1));
        if (first>count) first=count;
        memcpy(out,bytes+(t&(Capacity-1)),first);
        memcpy(out+first,bytes,count-first);
        tail.store(t+count,std::memory_order_release);
        return count;
    }
    void write(const uint8_t* in,size_t count) {
        const auto h=head.load(std::memory_order_relaxed);
        auto first=Capacity-(h&(Capacity-1));
        if (first>count) first=count;
        memcpy(bytes+(h&(Capacity-1)),in,first);
        memcpy(bytes,in+first,count-first);
        head.store(h+count,std::memory_order_release);
    }
};
struct Icy {
    unsigned interval=0, audioLeft=0, metadataLeft=0, stored=0;
    char data[768]={};
    void begin(unsigned bytes) { interval=audioLeft=bytes; metadataLeft=stored=0; }
    // Returns a contiguous audio run or consumes the next metadata fragment.
    size_t consume(const uint8_t*& at, size_t& remaining, const uint8_t*& audio, char (&title)[TitleSize]);
};
enum class Error { None, Busy, LowMemory, Wifi, Clock, Dns, Address, Tcp, Tls, Http, Format, Timeout, Cancelled };
enum class JobKind { Stream, Directory, Click };
struct Job {
    JobKind kind=JobKind::Stream;
    char url[UrlSize]={}, query[41]={};
    int64_t reference=0;
    uint16_t offset=0;
    uint8_t filter=0, count=0, scanned=0;
    bool allowHttp=false;
    Station* results=nullptr;
    Ring* ring=nullptr;
    std::atomic<bool> cancel{false}, done{false}, opened{false}, secure{true};
    Error error=Error::None;
    char title[TitleSize]={};
    std::atomic_flag titleLock=ATOMIC_FLAG_INIT;
    void putTitle(const char*);
    bool readTitle(char (&)[TitleSize]);
};
bool start(Job&);
const char* errorName(Error);

struct Store {
    Station presets[SavedSize], custom[SavedSize], favorites[SavedSize];
    Station lastStation;
    uint8_t presetCount=0, customCount=0, favoriteCount=0;
    bool reconnect=true, screenOff=false, allowHttp=false, restore=true, clicks=false;
    char last[37]={};
    unsigned nextCustom=1;
    void builtins();
    bool load();
    bool save() const;
};

enum class Page { Home, Presets, Favorites, Browser, Custom, Settings, Directory, Now, Text, CustomAction, Delete };
enum class State { Stopped, Connecting, Buffering, Playing, Retry, Failed };
struct Session {
    Store store;
    Station directory[PageSize], active, draft;
    Page page=Page::Home, list=Page::Presets, textBack=Page::Browser;
    State state=State::Stopped;
    uint16_t offset=0;
    uint8_t directoryCount=0, filter=0, scanned=0, attempt=0, customRow=0;
    int row=0, listRow=0;
    bool tuned=false, searching=false, muted=false, secure=true, disk=false, volumeDirty=false;
    bool click=false, selectionDirty=false;
    uint32_t due=0, progress=0, volumeAt=0, selectionAt=0;
    const char* message=nullptr;
    char title[TitleSize]={}, query[41]={}, input[UrlSize]={};
    uint16_t cursor=0;
    uint8_t field=0;
    const Station* items(unsigned& count) const;
};
} }
