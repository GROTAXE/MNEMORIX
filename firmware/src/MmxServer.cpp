#include "Mmx.h"
#include "MmxCatalog.h"
#include "Network.h"
#include "Storage.h"

#include <ArduinoJson.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <new>
#include <netinet/in.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef MNX_HOST
#include <random>
#else
#include <esp_system.h>
#include <nvs_flash.h>
#endif

namespace mnx {
namespace {
constexpr char Api[] = "/mmx/api/v1/";
constexpr char Diagnostic[] = "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>MMX Player</title><h1>:MMX PLAYER:</h1><p>Local Cardputer connection</p>"
    "<p>Install the matching MMX SD package into /MNEMORIX/MMX/WEB, then restart MMX.</p>";
constexpr char Landing[] = "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>MMX Player</title><h1>:MMX PLAYER:</h1><p>Connected to the local Cardputer network.</p>"
    "<p><a href=/mmx/>Open MMX Player</a></p><p>If this window cannot play media, open the URL shown on the Cardputer in your browser.</p>";
struct Asset { const char* url; const char* file; const char* type; };
constexpr Asset Assets[] = {
    {"/mmx/", "index.html", "text/html; charset=utf-8"}, {"/mmx/player.css", "player.css", "text/css; charset=utf-8"},
    {"/mmx/player.js", "player.js", "application/javascript; charset=utf-8"},
    {"/mmx/assets/cassette.svg", "assets/cassette.svg", "image/svg+xml"},
};
constexpr unsigned RequestSize = 2304, Chunk = 2048, ClientSlots = 3;
constexpr uint32_t ReadWindow = 10000;
constexpr uint32_t MaxAssetBytes = 128 * 1024;
enum Method { Get, Head, Post, Unsupported };

struct Request {
    Method method = Unsupported;
    char* path = nullptr;
    char* query = nullptr;
    const char* host = nullptr;
    const char* origin = nullptr;
    const char* range = nullptr;
    const char* cookie = nullptr;
    unsigned length = 0;
};

struct Peer {
    sockaddr_in address{};
    int fd = -1;
    uint32_t opened = 0, touched = 0, remaining = 0, bodyOffset = 0;
    unsigned used = 0, sent = 0, queued = 0;
    bool libraryRequest = false;
    bool answering = false, stream = false, parsed = false;
    Request request;
    FILE* file = nullptr;
    std::unique_ptr<char[]> body;
    char input[RequestSize + 1], output[512];
};

struct Server {
    MmxSettings config;
    MmxStatus status;
    const Storage* storage = nullptr;
    MmxCatalog catalog;
    using Peers = std::array<Peer, ClientSlots>;
    std::unique_ptr<Peers> peers;
    int http = -1, dns = -1;
    uint32_t activity = 0, generation = 0, requestWindow = 0, trafficAt = 0, sdBytes = 0, httpBytes = 0;
    unsigned requests = 0;
    bool frontend = false;
    char key[64] = {}, host[24] = {}, origin[32] = {};
    uint8_t dnsPacket[512];
};
Server& server() { static Server value; return value; }

void randomHex(char* output, unsigned bytes) {
    constexpr char Hex[] = "0123456789abcdef";
    uint8_t raw[16];
#ifdef MNX_HOST
    std::random_device device;
    for (unsigned i = 0; i < bytes; ++i) raw[i] = device();
#else
    esp_fill_random(raw, bytes);
#endif
    for (unsigned i = 0; i < bytes; ++i) {
        *output++ = Hex[raw[i] >> 4];
        *output++ = Hex[raw[i] & 15];
    }
    *output = 0;
}

// Use a dedicated namespace. A read or commit failure must never rotate a working key.
bool accessKey(char (&out)[64], const char* replacement) {
    if (replacement && !mmxPassword(replacement)) return false;
#ifdef MNX_HOST
    static char saved[64] = {};
    if (replacement) strcpy(saved, replacement);
    strcpy(out, saved);
    return true;
#else
    nvs_handle_t handle;
    if (nvs_flash_init() != ESP_OK || nvs_open("mnx_mmx", NVS_READWRITE, &handle) != ESP_OK) return false;
    size_t bytes = sizeof(out);
    auto result = replacement ? ESP_OK : nvs_get_str(handle, "ap_key", out, &bytes);
    if (!replacement && result == ESP_ERR_NVS_NOT_FOUND) {
        nvs_close(handle);
        out[0] = 0; // NetworkRadio generates the first key after enabling RF entropy.
        return true;
    }
    if (replacement) {
        strcpy(out, replacement);
        result = nvs_set_str(handle, "ap_key", out);
        if (result == ESP_OK) result = nvs_commit(handle);
    }
    nvs_close(handle);
    return result == ESP_OK && mmxPassword(out);
#endif
}

bool unsetOrSet(const char*& field, const char* value) {
    if (field) return false;
    field = value;
    return true;
}

bool parseRequest(char* line, Request& result) {
    char* next = strstr(line, "\r\n");
    if (!next) return false;
    *next = 0;
    char* uri = strchr(line, ' ');
    if (!uri) return false;
    *uri++ = 0;
    if (!strcmp(line, "GET")) result.method = Get;
    else if (!strcmp(line, "HEAD")) result.method = Head;
    else if (!strcmp(line, "POST")) result.method = Post;
    char* version = strchr(uri, ' ');
    if (!version) return false;
    *version++ = 0;
    if ((strcmp(version, "HTTP/1.1") && strcmp(version, "HTTP/1.0")) || uri[0] != '/' || strlen(uri) > 96
        || uri[1] == '/' || strstr(uri, "..")) return false;
    // The URL grammar contains literal ASCII only. Media filenames never enter a URL.
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(uri); *p; ++p)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9')
            || strchr("/.-_?=&", *p))) return false;
    result.path = uri;
    if ((result.query = strchr(uri, '?'))) *result.query++ = 0;
    bool haveLength = false;
    for (line = next + 2; line[0] != '\r'; line = next + 2) {
        next = strstr(line, "\r\n");
        if (!next) return false;
        *next = 0;
        char* value = strchr(line, ':');
        if (!value || value == line || line[0] == ' ' || line[0] == '\t') return false;
        *value++ = 0;
        for (const auto* c = line; *c; ++c)
            if (!((*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '-')) return false;
        while (*value == ' ' || *value == '\t') ++value;
        for (auto* end = value + strlen(value); end > value && (end[-1] == ' ' || end[-1] == '\t');) *--end = 0;
        if (!strcasecmp(line, "Host")) { if (!unsetOrSet(result.host, value)) return false; }
        else if (!strcasecmp(line, "Origin")) { if (!unsetOrSet(result.origin, value)) return false; }
        else if (!strcasecmp(line, "Range")) { if (!unsetOrSet(result.range, value)) return false; }
        else if (!strcasecmp(line, "Cookie")) { if (!unsetOrSet(result.cookie, value)) return false; }
        else if (!strcasecmp(line, "Transfer-Encoding")) return false;
        else if (!strcasecmp(line, "Content-Length")) {
            if (haveLength || !*value || strspn(value, "0123456789") != strlen(value) || strlen(value) > 2) return false;
            result.length = atoi(value);
            haveLength = true;
        }
    }
    return result.host && *result.host && (result.method == Post ? haveLength && result.length <= 12 : result.length == 0);
}

bool nonblock(int fd) {
#ifdef SO_NOSIGPIPE
    const int enabled = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled))) return false;
#endif
    return fcntl(fd, F_SETFL, O_NONBLOCK) == 0;
}

int bindSocket(uint32_t ip, uint16_t port, bool stream) {
    const auto fd = socket(AF_INET, stream ? SOCK_STREAM : SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    const int enabled = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled));
    sockaddr_in local{};
    local.sin_family = AF_INET;
    local.sin_port = htons(port);
    local.sin_addr.s_addr = htonl(ip);
    if (!nonblock(fd) || bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof(local)) || (stream && ::listen(fd, ClientSlots))) {
        ::close(fd);
        return -1;
    }
    return fd;
}

void drop(Server& s, Peer& p) {
    if (p.stream && s.status.streams) --s.status.streams;
    if (p.file) fclose(p.file);
    if (p.fd >= 0) ::close(p.fd);
    p.body.reset();
    p.fd = -1;
    p.file = nullptr;
    p.remaining = p.bodyOffset = p.used = p.sent = p.queued = 0;
    p.libraryRequest = false;
    p.request = {};
    p.answering = p.stream = p.parsed = false;
}

bool frontendValid() {
    char path[224];
    snprintf(path, sizeof(path), "%s/manifest.txt", mmxWebRoot());
    uint32_t bytes;
    if (!mmxRegular(path, &bytes) || bytes != 10) return false;
    auto* file = fopen(path, "rb");
    if (!file) return false;
    char manifest[10];
    const bool match = fread(manifest, 1, sizeof(manifest), file) == sizeof(manifest) && !memcmp(manifest, "MMX-WEB/1\n", 10);
    fclose(file);
    if (!match) return false;
    for (const auto& asset : Assets) {
        snprintf(path, sizeof(path), "%s/%s", mmxWebRoot(), asset.file);
        if (!mmxRegular(path, &bytes) || bytes > MaxAssetBytes) return false;
    }
    return true;
}

void answer(Peer& p, const char* status, const char* type, uint32_t length, const char* extra = "") {
    p.answering = true;
    p.sent = 0;
    const int header = snprintf(p.output, sizeof(p.output),
        "HTTP/1.1 %s\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
        "Referrer-Policy: no-referrer\r\nContent-Type: %s\r\nContent-Length: %lu\r\n%s\r\n", status, type,
        (unsigned long)length, extra);
    p.queued = header > 0 && unsigned(header) < sizeof(p.output) ? header : 0;
    p.remaining = p.request.method == Head || !p.queued ? 0 : length;
}

void literal(Peer& p, const char* status, const char* message, const char* type = "text/plain; charset=utf-8", const char* extra = "") {
    const auto length = strlen(message);
    if (length > RequestSize) { answer(p, "500 Internal Server Error", type, 0); return; }
    memcpy(p.input, message, length);
    answer(p, status, type, length, extra);
}

void json(Peer& p, const JsonDocument& doc) {
    const auto length = measureJson(doc);
    if (doc.overflowed() || length > 7000) { literal(p, "503 Service Unavailable", "Response limit"); return; }
    p.body.reset(new (std::nothrow) char[length + 1]);
    if (!p.body) { literal(p, "503 Service Unavailable", "Memory limit"); return; }
    serializeJson(doc, p.body.get(), length + 1);
    answer(p, "200 OK", "application/json", length);
}

void fileResponse(Server& s, Peer& p, FILE* file, uint32_t size, const char* type, bool media, const char* extension = nullptr) {
    if (!file || !size) {
        if (file) fclose(file);
        literal(p, "404 Not Found", "File unavailable");
        return;
    }
    const auto* requestRange = media ? p.request.range : nullptr;
    MmxRange range;
    char extra[192];
    if (!mmxRange(requestRange, size, range) || fseek(file, range.first, SEEK_SET)) {
        fclose(file);
        snprintf(extra, sizeof(extra), "Accept-Ranges: bytes\r\nContent-Range: bytes */%lu\r\n", (unsigned long)size);
        answer(p, "416 Range Not Satisfiable", "text/plain", 0, extra);
        return;
    }
    if (media && p.request.method == Get) {
        for (auto& other : *s.peers) {
            if (!other.stream) continue;
            if (other.address.sin_addr.s_addr != p.address.sin_addr.s_addr) {
                fclose(file);
                literal(p, "503 Service Unavailable", "One audio stream is already active", "text/plain", "Retry-After: 1\r\n");
                return;
            }
            drop(s, other);
        }
        ++s.status.streams;
        p.stream = true;
    }
    extra[0] = 0;
    if (requestRange)
        snprintf(extra, sizeof(extra), "Accept-Ranges: bytes\r\nContent-Range: bytes %lu-%lu/%lu\r\n",
            (unsigned long)range.first, (unsigned long)range.last, (unsigned long)size);
    else if (media) strcpy(extra, "Accept-Ranges: bytes\r\n");
    else strcpy(extra, "Content-Security-Policy: default-src 'self'; object-src 'none'; frame-ancestors 'none'; base-uri 'none'\r\n");
    if (extension) snprintf(extra + strlen(extra), sizeof(extra) - strlen(extra), "Content-Disposition: attachment; filename=mmx.%s\r\n", extension);
    p.file = file;
    if (p.request.method == Head) {
        fclose(file);
        p.file = nullptr;
    }
    answer(p, requestRange ? "206 Partial Content" : "200 OK", type, range.last - range.first + 1, extra);
}

bool queryOffset(const char* query, unsigned& offset) {
    offset = 0;
    if (!query) return true;
    if (strncmp(query, "offset=", 7)) return false;
    query += 7;
    if (!*query || strlen(query) > 3 || strlen(query) != strspn(query, "0123456789")) return false;
    offset = atoi(query);
    return true;
}

void identifier(const Server& s, bool memories, unsigned index, char* id, size_t size) {
    snprintf(id, size, "%08lx%c%02x", (unsigned long)s.generation, memories ? 'v' : 'm', index);
}

void listing(Server& s, Peer& p, bool memories) {
    unsigned offset;
    if (!queryOffset(p.request.query, offset)) { literal(p, "400 Bad Request", "Invalid offset"); return; }
    JsonDocument data;
    const auto count = s.catalog.count(memories);
    const auto end = std::min(count, offset + MmxPageSize);
    data["total"] = count;
    data["next"] = end < count ? int(end) : -1;
    data["limited"] = s.catalog.limited();
    auto entries = data["items"].to<JsonArray>();
    for (unsigned i = offset; i < end; ++i) {
        char id[12];
        identifier(s, memories, i, id, sizeof(id));
        if (memories) {
            const auto& note = *s.catalog.memoryAt(i);
            auto item = entries.add<JsonObject>();
            item["id"] = JsonString(id);
            item["title"] = JsonString(note.title);
            item["category"] = JsonString(note.category);
            item["date"] = JsonString(note.created);
            item["timeQuality"] = JsonString(note.timeQuality);
            item["duration"] = note.seconds;
            item["quality"] = note.rate == 8000 ? "Low" : note.rate == 24000 ? "High" : "Normal";
            char shortId[9];
            snprintf(shortId, sizeof(shortId), "%.8s", note.id);
            item["note"] = JsonString(shortId);
        } else {
            const auto& track = *s.catalog.musicAt(i);
            auto item = entries.add<JsonObject>();
            item["id"] = JsonString(id);
            item["title"] = track.title;
            item["artist"] = track.artist;
            item["album"] = track.album;
            item["duration"] = track.seconds;
            const auto* slash = strrchr(track.relative, '/');
            char folder[160] = {};
            if (slash) memcpy(folder, track.relative, slash - track.relative);
            item["folder"] = JsonString(folder);
            item["format"] = mmxExtension(track.format);
            if (track.cover) item["cover"] = true;
        }
    }
    json(p, data);
}

bool assetRoute(Server& s, Peer& p) {
    for (const auto& asset : Assets) {
        if (strcmp(asset.url, p.request.path)) continue;
        char path[224];
        snprintf(path, sizeof(path), "%s/%s", mmxWebRoot(), asset.file);
        uint32_t size = 0;
        const auto* type = asset.type;
        auto* file = mmxRegular(path, &size) && size <= MaxAssetBytes ? fopen(path, "rb") : nullptr;
        fileResponse(s, p, file, size, type, false);
        return true;
    }
    return false;
}

void route(Server& s, Peer& p, uint32_t now) {
    const auto& request = p.request;
    if (request.method == Unsupported) { literal(p, "405 Method Not Allowed", "Method unavailable"); return; }
    if (strcmp(request.host, s.host)) {
        char bare[16];
        mmxIpText(s.config.ip, bare, sizeof(bare));
        if (strcmp(request.host, bare)) {
            char extra[80];
            snprintf(extra, sizeof(extra), "Location: %s/\r\n", s.origin);
            answer(p, request.method == Post ? "403 Forbidden" : "302 Found", "text/plain", 0, extra);
            return;
        }
    }
    if (request.origin && strcmp(request.origin, s.origin)) { literal(p, "403 Forbidden", "Use the local origin"); return; }
    const auto* path = request.path;
    if (request.method == Post) {
        literal(p, "405 Method Not Allowed", "Read-only media server");
        return;
    }
    if (!strcmp(path, "/") || (!s.frontend && !strcmp(path, "/mmx/"))) {
        literal(p, "200 OK", s.frontend ? Landing : Diagnostic, "text/html; charset=utf-8");
        return;
    }
    if (!s.frontend) { literal(p, "404 Not Found", "Install compatible frontend"); return; }
    if (assetRoute(s, p)) return;
    if (strncmp(path, Api, sizeof(Api) - 1)) { literal(p, "404 Not Found", "Endpoint unavailable"); return; }
    path += sizeof(Api) - 1;
    if (!strcmp(path, "status")) {
        JsonDocument status;
        status["online"] = true;
        status["music"] = true;
        status["memories"] = s.config.memories;
        status["voiceAvailable"] = s.config.memories;
        status["downloads"] = s.config.downloads;
        json(p, status);
        return;
    }
    p.libraryRequest = true;
    s.activity = now;
    if (!strcmp(path, "libraries")) {
        JsonDocument counts;
        counts["music"] = s.catalog.count(false);
        if (s.config.memories) counts["memories"] = s.catalog.count(true);
        counts["limited"] = s.catalog.limited();
        json(p, counts);
        return;
    }
    const bool listMusic = !strcmp(path, "music"), listMemories = !strcmp(path, "memories");
    if (listMusic || listMemories) {
        if (listMemories && !s.config.memories) literal(p, "403 Forbidden", "Voice sharing is off");
        else listing(s, p, listMemories);
        return;
    }
    const bool cover = !strncmp(path, "cover/", 6);
    if (!cover && strncmp(path, "media/", 6)) { literal(p, "404 Not Found", "Endpoint unavailable"); return; }
    const auto* id = path + 6;
    if (strlen(id) != 11 || (id[8] != 'm' && id[8] != 'v') || strspn(id + 9, "0123456789abcdef") != 2) {
        literal(p, "404 Not Found", "Media ID unavailable");
        return;
    }
    const bool memories = id[8] == 'v';
    if (memories && !s.config.memories) { literal(p, "403 Forbidden", "Voice sharing is off"); return; }
    const auto index = strtoul(id + 9, nullptr, 16);
    char expected[12];
    identifier(s, memories, index, expected, sizeof(expected));
    const auto* track = !memories ? s.catalog.musicAt(index) : nullptr;
    const auto* noteInfo = memories ? s.catalog.memoryAt(index) : nullptr;
    if (strcmp(id, expected) || (!track && !noteInfo) || (memories && cover)) {
        literal(p, "404 Not Found", "Media ID unavailable");
        return;
    }
    const bool download = request.query && !strcmp(request.query, "download=1");
    if (request.query && (!download || cover || !s.config.downloads)) { literal(p, "403 Forbidden", "Download action unavailable"); return; }
    uint32_t size = 0;
    const auto format = memories ? MmxFormat::Wav : track->format;
    const char* type = mmxMime(format);
    FILE* file;
    if (cover) file = s.catalog.openCover(*track, size, type);
    else if (memories) {
        Note note;
        file = s.storage->openPublishedNote(noteInfo->id, note);
        size = note.size;
    } else file = s.catalog.openMusic(*track, size);
    fileResponse(s, p, file, size, type, !cover, download ? mmxExtension(format) : nullptr);
}

bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }

void readPeer(Server& s, Peer& p, uint32_t now) {
    if (now - p.opened >= ReadWindow || p.used == RequestSize) { drop(s, p); return; }
    const auto received = recv(p.fd, p.input + p.used, RequestSize - p.used, 0);
    if (received <= 0) { if (!received || !wouldBlock()) drop(s, p); return; }
    if (memchr(p.input + p.used, 0, received)) { drop(s, p); return; }
    p.used += received;
    p.input[p.used] = 0;
    p.touched = now;
    auto* split = p.parsed ? p.input + p.sent : strstr(p.input, "\r\n\r\n");
    if (!split) return;
    if (!p.parsed) {
        p.sent = split + 4 - p.input;
        if (!parseRequest(p.input, p.request)) { literal(p, "400 Bad Request", "Invalid request"); return; }
        p.parsed = true;
        split += 4;
    }
    if (p.used < p.sent + p.request.length) return;
    if (p.used != p.sent + p.request.length) { literal(p, "400 Bad Request", "One request per connection"); return; }
    if (now - s.requestWindow >= 10000) { s.requestWindow = now; s.requests = 0; }
    if (++s.requests > 120) { literal(p, "429 Too Many Requests", "Request limit"); return; }
    route(s, p, now);
}

void writePeer(Server& s, Peer& p, uint32_t now) {
    if (now - p.touched >= ReadWindow) { drop(s, p); return; }
    if (!p.queued) { drop(s, p); return; }
    const char* payload = p.output;
    unsigned wanted = p.queued - p.sent;
    if (!wanted) {
        if (!p.remaining) { drop(s, p); return; }
        // Keep a partially sent SD chunk in this connection's former request buffer.
        if (p.file && !p.used) {
            p.used = fread(p.input, 1, std::min<unsigned>(Chunk, p.remaining), p.file);
            s.sdBytes += p.used;
            if (!p.used) { s.status.error = "SD read interrupted"; drop(s, p); return; }
        }
        payload = p.file ? p.input : (p.body ? p.body.get() : p.input) + p.bodyOffset;
        wanted = p.file ? p.used : std::min<unsigned>(Chunk, p.remaining);
    }
#ifdef MSG_NOSIGNAL
    constexpr int Flags = MSG_NOSIGNAL;
#else
    constexpr int Flags = 0;
#endif
    const auto sent = send(p.fd, payload + (p.sent < p.queued ? p.sent : 0), wanted, Flags);
    if (sent <= 0) { if (!sent || !wouldBlock()) drop(s, p); return; }
    p.touched = now;
    if (p.libraryRequest) s.activity = now;
    if (p.sent < p.queued) {
        p.sent += sent;
        if (p.sent == p.queued) p.used = 0;
        return;
    }
    p.remaining -= sent;
    s.httpBytes += sent;
    if (!p.file) p.bodyOffset += sent;
    else {
        p.used -= sent;
        if (p.used) memmove(p.input, p.input + sent, p.used);
    }
    if (!p.remaining) drop(s, p);
}

void allowPeers(Server& s, uint32_t now) {
    for (auto& peer : *s.peers) {
        if (peer.fd >= 0) continue;
        socklen_t addressSize = sizeof(peer.address);
        const auto fd = accept(s.http, reinterpret_cast<sockaddr*>(&peer.address), &addressSize);
        if (fd < 0) return;
        if ((ntohl(peer.address.sin_addr.s_addr) & 0xffffff00) != (s.config.ip & 0xffffff00) || !nonblock(fd)) { ::close(fd); return; }
        peer.fd = fd;
        peer.opened = peer.touched = now;
        return;
    }
}

void dnsTick(Server& s) {
    sockaddr_in peer{};
    socklen_t addressSize = sizeof(peer);
    auto* packet = s.dnsPacket;
    const auto length = recvfrom(s.dns, packet, 512, 0, reinterpret_cast<sockaddr*>(&peer), &addressSize);
    if (length <= 0 || (ntohl(peer.sin_addr.s_addr) & 0xffffff00) != (s.config.ip & 0xffffff00)) return;
    const auto response = mmxDns(packet, length, 512, s.config.ip);
    if (response) sendto(s.dns, packet, response, 0, reinterpret_cast<sockaddr*>(&peer), addressSize);
}
}

MmxServer& mmxServer() { static MmxServer service; return service; }
const MmxSettings& MmxServer::options() const { return server().config; }
const MmxStatus& MmxServer::status() const { return server().status; }
const char* MmxServer::password() const { return server().key; }
bool MmxServer::savePassword(const char* password) {
    char key[64] = {};
    const bool saved = accessKey(key, password);
    wipeSecret(key, sizeof(key));
    return saved;
}
void MmxServer::setPassword(const char* password) {
    if (mmxPassword(password)) strcpy(server().key, password);
}

bool MmxServer::prepare(const MmxSettings& config, const Storage& storage, const char* password, uint32_t now) {
    close();
    auto& s = server();
    s.status = {};
    s.config = config;
    s.storage = &storage;
    if (!storage.cardMounted() || !storage.directoriesReady() || !s.catalog.begin(config.memories)) {
        close("Check SD and MMX folders");
        return false;
    }
    s.frontend = frontendValid();
    if (!accessKey(s.key, *password ? password : nullptr)) { close("AP key storage error"); return false; }
    s.activity = s.requestWindow = s.trafficAt = now;
    s.requests = s.sdBytes = s.httpBytes = 0;
    s.status.state = MmxState::Indexing;
    return true;
}

bool MmxServer::listen(uint32_t now, uint16_t httpPort, uint16_t dnsPort) {
    auto& s = server();
    if (s.status.state != MmxState::Starting) return false;
    s.peers.reset(new (std::nothrow) Server::Peers);
    if (!s.peers) { close("No memory for media clients"); return false; }
    s.http = bindSocket(s.config.ip, httpPort, true);
    s.dns = bindSocket(s.config.ip, dnsPort, false);
    if (s.http < 0 || s.dns < 0) { close("HTTP or DNS bind failed"); return false; }
    char generation[9];
    randomHex(generation, 4);
    s.generation = strtoul(generation, nullptr, 16);
    char ip[16];
    mmxIpText(s.config.ip, ip, sizeof(ip));
    if (httpPort == 80) snprintf(s.host, sizeof(s.host), "%s", ip);
    else snprintf(s.host, sizeof(s.host), "%s:%u", ip, httpPort);
    snprintf(s.origin, sizeof(s.origin), "http://%s", s.host);
    s.status.state = s.frontend ? MmxState::Ready : MmxState::Diagnostic;
    if (!s.frontend) s.status.error = "Copy MMX SD package";
    s.activity = now;
    return true;
}

void MmxServer::tick(uint32_t now) {
    auto& s = server();
    if (s.status.state == MmxState::Indexing) {
        if (s.catalog.step(*s.storage)) {
            s.status.music = s.catalog.count(false);
            s.status.memories = s.catalog.count(true);
            s.status.limited = s.catalog.limited();
            s.status.state = MmxState::Starting;
        }
        return;
    }
    if (s.http < 0) return;
    dnsTick(s);
    allowPeers(s, now);
    for (auto& peer : *s.peers) if (peer.fd >= 0) {
        if (peer.answering) writePeer(s, peer, now);
        else readPeer(s, peer, now);
    }
    const auto span = now - s.trafficAt;
    if (span >= 2000) {
        s.status.sdKib = uint64_t(s.sdBytes) * 1000 / span / 1024;
        s.status.httpKib = uint64_t(s.httpBytes) * 1000 / span / 1024;
        s.sdBytes = s.httpBytes = 0;
        s.trafficAt = now;
    }
}

void MmxServer::disconnectClients() {
    auto& s = server();
    if (s.peers) for (auto& p : *s.peers) drop(s, p);
}

void MmxServer::close(const char* reason) {
    auto& s = server();
    if (s.http >= 0) ::close(s.http);
    if (s.dns >= 0) ::close(s.dns);
    s.http = s.dns = -1;
    disconnectClients();
    s.peers.reset();
    s.catalog.clear();
    s.storage = nullptr;
    wipeSecret(s.key, sizeof(s.key));
    s.status.state = reason ? MmxState::Error : MmxState::Stopped;
    s.status.error = reason;
}

bool MmxServer::expired(uint32_t now) const {
    const auto& s = server();
    return s.http >= 0 && s.config.idleSeconds && now - s.activity >= s.config.idleSeconds * 1000u;
}
}
