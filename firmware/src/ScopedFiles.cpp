#include "ScopedFiles.h"
#include <cerrno>
#include <cstring>
#include <strings.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

#ifndef MNX_SD_MOUNT
#define MNX_SD_MOUNT "/sd"
#endif
namespace mnx {
namespace {
constexpr char root[] = MNX_SD_MOUNT "/MNEMORIX";
uint32_t crc(uint32_t value, const void* p, size_t n) {
    auto* data = static_cast<const uint8_t*>(p);
    value = ~value;
    while (n--) {
        value ^= *data++;
        for (int i = 0; i < 8; ++i) value = (value >> 1) ^ ((0u - (value & 1)) & 0xedb88320u);
    }
    return ~value;
}

bool number(const char* hex, uint32_t& val, int digits = 8) {
    val = 0;
    for (int i = 0; i < digits; ++i) {
        char c = hex[i];
        if (c >= '0' && c <= '9') val = val * 16 + c - '0';
        else if (c >= 'a' && c <= 'f') val = val * 16 + c - 'a' + 10;
        else return false;
    }
    return true;
}

bool component(const char* s, size_t n) {
    if (!n || s[0] == '.' || s[0] == ' ' || s[n-1] == '.' || s[n-1] == ' ') return false;
    for (size_t i = 0; i < n; ++i) {
        auto c = uint8_t(s[i]);
        if (c < 32 || c == 127 || strchr("/\\:*?\"<>|~%", c)) return false;
        if (c < 128) continue;
        // FatFs UTF-8. Reject overlong separators, surrogates and invalid continuations.
        if (c < 0xc2 || c > 0xf4) return false;
        unsigned rest = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        if (i + rest >= n) return false;
        auto b = uint8_t(s[i+1]);
        if ((c==0xe0 && b<0xa0) || (c==0xed && b>=0xa0) || (c==0xf0 && b<0x90) || (c==0xf4 && b>=0x90)) return false;
        while (rest--) if ((s[++i] & 0xc0) != 0x80) return false;
    }
    return true;
}

bool path(char (&out)[256], const char* relative, bool modify) {
    if (!relative || !*relative || strlen(relative) + sizeof(root) >= sizeof(out)) return false;
    strcpy(out, root);
#ifdef MNX_HOST
    struct stat st{};
    if (lstat(out, &st) || !S_ISDIR(st.st_mode)) return false;
#endif
    for (auto* p = relative; ; ) {
        size_t n = strcspn(p, "/");
        if (!component(p,n)) return false;
        if (p == relative) {
            for (size_t i=0; i<n; ++i) if (uint8_t(p[i]) >= 128) return false;
            const char* protectedNames[] = {"CONFIG","SYSTEM","TEMP","QUEUE","RECOVERY","RECORDINGS","LOGS"};
            for (unsigned i=0; i<7; ++i) {
                if ((modify || i < 3) && strlen(protectedNames[i]) == n &&
                    !strncasecmp(p, protectedNames[i], n)) return false;
            }
        }
        strcat(out, "/");
        strncat(out, p, n);
#ifdef MNX_HOST
        if (!lstat(out, &st)) {
            if (S_ISLNK(st.st_mode) || (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))) return false;
        } else if (errno != ENOENT) return false;
#endif
        if (!p[n]) return true;
        p += n + 1;
    }
}

bool unused(const char* name) {
    struct stat info{};
    return stat(name, &info) && errno == ENOENT;
}
}

void ScopedFiles::cancel() {
    if (file) fclose(file);
    if (dir) closedir(dir);
    if (writing) unlink(partial);
    file = nullptr;
    dir = nullptr;
    writing = false;
    used = done = hash = 0;
}

bool ScopedFiles::request() {
    uint32_t expected;
    bool valid = used >= 15 && used < Max && !memcmp(line, "MNX1\t", 5) && line[13] == '\t'
        && !memchr(line, 0, used) && number(line+5, expected) && expected == crc(0, line+14, used-14);
    if (valid) line[used] = 0;
    used = 0;
    char* body = reply + 14;
    strcpy(body, "OK");
    if (!valid || !execute(line+14)) {
        cancel();
        strcpy(body, "ERR");
    }
    snprintf(reply, 14, "MNX1\t%08x", unsigned(crc(0, body, strlen(body))));
    reply[13] = '\t';
    return strcmp(body, "ERR") != 0;
}

bool ScopedFiles::execute(char* cmd) {
    char* a = strchr(cmd, '\t');
    if (a) *a++ = 0;
    char* b = a ? strchr(a, '\t') : nullptr;
    if (b) *b++ = 0;
    char* out = reply + 14;
    if (!strcmp(cmd, "RESET")) { cancel(); return true; }
    if (!strcmp(cmd, "NEXT") && !a) {
        if (dir) {
            for (int i=0; i<8; ++i) {
                errno = 0;
                auto* e = readdir(dir);
                if (!e) {
                    if (errno) return false;
                    cancel();
                    strcpy(out,"END");
                    return true;
                }
                if (!component(e->d_name, strlen(e->d_name))) continue;
                snprintf(out, Max-14, "%c\t%s", e->d_type == DT_DIR ? 'D' : 'F', e->d_name);
                return true;
            }
            return true;
        }
        if (!file || writing) return false;
        uint8_t data[Block];
        auto n = fread(data, 1, Block, file);
        if (ferror(file)) return false;
        if (!n) {
            snprintf(out, Max-14, "END\t%08x\t%08x", unsigned(done), unsigned(hash));
            cancel();
            return true;
        }
        bytes += n;
        done += n;
        hash = crc(hash, data, n);
        strcpy(out, "DATA\t");
        constexpr char hex[] = "0123456789abcdef";
        for (unsigned i=0; i<n; ++i) {
            out[5+i*2] = hex[data[i]>>4];
            out[6+i*2] = hex[data[i]&15];
        }
        out[5+n*2] = 0;
        return true;
    }
    if (writing && a) {
        if (!strcmp(cmd,"DATA") && !b) {
            const size_t n = strlen(a);
            if (!n || n%2 || n > Block*2 || done > 0x7fffffff - n/2) return false;
            for (size_t i=0; i<n/2; ++i) {
                uint32_t v;
                if (!number(a+i*2,v,2)) return false;
                a[i] = char(v);
            }
            if (fwrite(a, 1, n/2, file) != n/2) return false;
            done += n/2;
            bytes += n/2;
            hash = crc(hash, a, n/2);
            return true;
        }
        uint32_t len, value;
        if (strcmp(cmd,"COMMIT") || !b || strlen(a)!=8 || strlen(b)!=8 ||
            !number(a,len) || !number(b,value) || len!=done || value!=hash ||
            fflush(file) || fsync(fileno(file))) return false;
        int result = fclose(file);
        file = nullptr;
        if (result || !unused(destination) || rename(partial,destination)) return false;
        writing = false;
        cancel();
        return true;
    }
    if (file || dir) return false;
    if (!strcmp(cmd,"EJECT") && !a) { eject = true; return true; }
    if (!strcmp(cmd,"LIST") && !b) {
        if (a && !path(destination,a,false)) return false;
        dir = opendir(a ? destination : root);
        return dir;
    }
    bool read = !strcmp(cmd,"GET");
    if (!path(destination,a,!read)) return false;
    if (b) return !strcmp(cmd,"MOVE") && path(partial,b,true) && unused(partial) && !rename(destination,partial);
    if (read) return (file = fopen(destination, "rb")) != nullptr;
    if (!strcmp(cmd,"MKDIR")) return !mkdir(destination,0775);
    if (!strcmp(cmd,"DELETE")) return !unlink(destination);
    if (strcmp(cmd,"PUT") || !unused(destination)) return false;
    for (unsigned i=0; i<8; ++i) {
        snprintf(partial, sizeof(partial), "%s/.mnx-%u.part", root, i);
        if (!unused(partial)) continue;
        int fd = open(partial, O_CREAT|O_EXCL|O_WRONLY, 0600);
        if (fd < 0) { if (errno == EEXIST) continue; return false; }
        writing = true;
        file = fdopen(fd, "wb");
        if (!file) close(fd);
        return file;
    }
    return false;
}
}
