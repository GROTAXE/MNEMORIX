#pragma once
#include "ScopedFiles.h"
#include "Storage.h"
#include <memory>
#include <atomic>

namespace mnx {

struct MmxConnect {
    enum Page { Home, Settings, Behavior, Diagnostics, Info, Warning, Stop, CaptureBlocked };
    Page page = Home;
    bool fromSettings = false, focusSet = false, full = false;
    bool active = false, stopping = false, host = false, suspended = false, seen = false;
    bool unexpected = false, available = false;
    int row = 0;
    uint32_t last = 0;
    uint64_t bytes = 0;
    const char* error = nullptr;
    std::unique_ptr<ScopedFiles> files;
    void begin();
    bool start(Storage& sd, bool raw);
    bool tick(Storage& sd, uint32_t now);
    void stop(bool lost = false);
    const char* state(uint32_t now) const;

    // Only the USB task performs block I/O. The loop drains that task before remount.
    int32_t transfer(bool write, uint32_t lba, uint32_t offset, uint8_t* data, uint32_t size);
    bool sync();
    void ejected();
private:
    uint32_t sectors = 0;
    std::atomic<uint32_t> exporting{0}, inside{0}, pending{0}, eject{0}, ioError{0};
};
}
