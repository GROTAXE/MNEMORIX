#pragma once
#include <cstdio>
#include <cstdint>
#include <dirent.h>

namespace mnx {

// Stop-and-wait. One checked request and one open handle per physical session.
struct ScopedFiles {
    static constexpr unsigned Block = 512, Max = 2*Block + 48;
    char line[Max] = {}, reply[Max] = {};
    unsigned used = 0;
    uint64_t bytes = 0;
    bool eject = false;
    bool request();
    void cancel();
    ~ScopedFiles() { cancel(); }
private:
    FILE* file = nullptr;
    DIR* dir = nullptr;
    char destination[256] = {}, partial[256] = {};
    bool writing = false;
    uint32_t done = 0, hash = 0;
    bool execute(char* cmd);
};
}
