#include "Storage.h"

#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>

namespace mnx {

bool exists(const char* path) {
    struct stat status = {};
    return stat(path, &status) == 0;
}

bool writeAll(int fd, const void* data, size_t count) {
    auto* bytes = static_cast<const uint8_t*>(data);
    while (count) {
        const auto written = write(fd, bytes, count);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) {
            if (written == 0) errno = ENOSPC;
            return false;
        }
        bytes += written;
        count -= written;
    }
    return true;
}

bool syncFile(FILE* file) {
    return fflush(file) == 0 && fsync(fileno(file)) == 0;
}

bool closeChecked(FILE* file) {
    return fclose(file) == 0;
}

bool replaceFile(const char* path, const char* pending, const char* backup) {
    if (exists(path)) {
        if (exists(backup) && unlink(backup) != 0) return false;
        if (rename(path, backup) != 0) return false;
    }
    if (rename(pending, path) != 0) {
        if (!exists(path) && exists(backup)) rename(backup, path);
        return false;
    }
    if (exists(backup)) unlink(backup);
    return true;
}

}
