#pragma once
#include "MmxCatalog.h"
namespace mnx {

struct LibraryNavigation {
    static int step(int at, int count, int by) {
        return count < 2 ? 0 : (at + count + by) % count;
    }
    int repeat(int press, int held, uint32_t now) {
        if (held != direction) direction = 0;
        if (press) {
            direction = press;
            since = last = now;
            return press;
        }
        if (!direction || now - since < 350 || now - last < (now - since < 1500 ? 120u : 65u))
            return 0;
        last = now;
        return direction;
    }
    int direction = 0;
    uint32_t since = 0, last = 0;
};

struct MusicBrowser {
    bool active = false;
    int index = 0, count = 0;
    const char* error = nullptr;
    void scan();
    bool tick();
    void close();
    bool folder(int at) const { return (items->offset[at] & 0x8000) != 0; }
    const char* name(int at) const { return items->names + (items->offset[at] & 0x7fff); }
    bool enter();
    bool back();
    bool track(int by);
    bool scanning() const { return dir; }
    void path(char (&out)[256]) const;
    ~MusicBrowser() { close(); }
private:
    struct Items { uint16_t offset[128]; char names[6144]; };
    std::unique_ptr<Items> items;
    DIR* dir = nullptr;
    unsigned used = 0;
    char root[256] = {}, wanted[256] = {};
};
bool prepareMusic();
void musicMetadata(FILE*, uint32_t, MmxTrack&);
}
