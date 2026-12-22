#include "Storage.h"
#include "FutureIntegration.h"
#include "Hal.h"

#include <ArduinoJson.h>
#include <dirent.h>
#include <fcntl.h>
#include <mbedtls/sha256.h>
#include <sys/stat.h>
#include <unistd.h>

namespace mnx {
namespace {

#ifndef MNX_SD_MOUNT
#define MNX_SD_MOUNT "/sd"
#endif
#define MNX_SD_ROOT MNX_SD_MOUNT "/MNEMORIX"
constexpr char Root[] = MNX_SD_ROOT;
constexpr char Log[] = MNX_SD_ROOT "/LOGS/storage.log";
constexpr char Recordings[] = MNX_SD_ROOT "/RECORDINGS";
constexpr char Temp[] = MNX_SD_ROOT "/TEMP";
constexpr char Recovery[] = MNX_SD_ROOT "/RECOVERY";

bool validId(const char* id) {
    if (strlen(id) != IdLength) return false;
    for (size_t i = 0; i < IdLength; ++i) {
        const char c = id[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return false;
        } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}

bool entryId(const dirent& entry, const char* ext, char (&id)[IdLength + 1]) {
    if (strlen(entry.d_name) != IdLength + strlen(ext)
        || strcasecmp(entry.d_name + IdLength, ext) != 0 || entry.d_type == DT_DIR) return false;
    for (size_t i = 0; i < IdLength; ++i) id[i] = tolower(static_cast<unsigned char>(entry.d_name[i]));
    id[IdLength] = 0;
    return validId(id);
}

struct Path {
    char value[96];
    Path(const char* dir, const char* id, const char* suffix) {
        snprintf(value, sizeof(value), "%s/%s%s", dir, id, suffix);
    }
    operator const char*() const { return value; }
};

void uuid(char* output, uint8_t (&bytes)[16], uint8_t version) {
    bytes[6] = (bytes[6] & 15) | (version << 4);
    bytes[8] = (bytes[8] & 63) | 128;
    snprintf(output, IdLength + 1, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
        bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7],
        bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]);
}

bool closeWrite(FILE* file, bool written) {
    const bool success = written && syncFile(file);
    const int error = errno;
    const bool closed = closeChecked(file);
    if (!success) errno = error ? error : EIO;
    return success && closed;
}

bool loadJson(const char* path, JsonDocument& json) {
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    bool ok = fseek(file, 0, SEEK_END) == 0;
    const long size = ok ? ftell(file) : -1;
    char data[2048];
    ok = size > 0 && size < static_cast<long>(sizeof(data)) && fseek(file, 0, SEEK_SET) == 0
        && fread(data, 1, size, file) == static_cast<size_t>(size)
        && !deserializeJson(json, data, size, DeserializationOption::NestingLimit(3));
    fclose(file);
    return ok;
}

void safeText(char* out, size_t size, const char* in) {
    size_t i = 0;
    for (; i + 1 < size && in[i]; ++i) {
        const unsigned char c = in[i];
        out[i] = c < 32 || c > 126 ? ' ' : c;
    }
    out[i] = 0;
}

}

bool Storage::begin() {
    const uint64_t mac = ESP.getEfuseMac();
    uint8_t identity[32] = {};
    const char domain[] = "GRTX-MNX-001/device/v1";
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts_ret(&sha, 0);
    mbedtls_sha256_update_ret(&sha, reinterpret_cast<const uint8_t*>(domain), sizeof(domain));
    mbedtls_sha256_update_ret(&sha, reinterpret_cast<const uint8_t*>(&mac), sizeof(mac));
    mbedtls_sha256_finish_ret(&sha, identity);
    mbedtls_sha256_free(&sha);
    uint8_t bytes[16];
    memcpy(bytes, identity, sizeof(bytes));
    uuid(device, bytes, 8);

    if (!mounted) {
        errno = 0;
        if (!mountCard()) {
            report(cardMountError(), "mount (FatFs/VFS status)", MNX_SD_MOUNT, cardMountResult(), errno);
            return false;
        }
        mounted = true;
    }
    return repair();
}

bool Storage::remount() {
    unmountCard();
    mounted = directories = writable = false;
    return begin();
}

const char* sdMessage(SdIssue issue) {
    static const char* const messages[] = {"No storage error", "Card not detected", "Mount failed",
        "Directory setup failed", "Storage not writable", "Insufficient free space", "Cannot create WAV",
        "WAV header write failed", "Audio data write failed", "Metadata write failed",
        "File finalization failed", "Recovery required", "Path is not a directory"};
    return messages[unsigned(issue)];
}

const char* sdAction(SdIssue issue) {
    switch (issue) {
        case SdIssue::NoCard:
        case SdIssue::Mount: return "Insert FAT32 SD and remount";
        case SdIssue::Conflict: return "Move conflicting path on PC";
        case SdIssue::Directory: return "Use Repair Directory Structure";
        case SdIssue::Full: return "Free space, then test SD";
        case SdIssue::Metadata:
        case SdIssue::Finalize:
        case SdIssue::Data:
        case SdIssue::Recovery: return "Use Storage > Run Recovery";
        default: return "Use Storage > Write test";
    }
}

const char* Storage::filesystem() const { return mounted ? cardFilesystem() : "--"; }

void Storage::report(SdIssue issue, const char* operation, const char* path, long result, int error) const {
    diagnostic.store(issue);
    if (issue != SdIssue::None) {
        char line[256];
        const int length = snprintf(line, sizeof(line), "SD-%03u op=%s path=%s rc=%ld errno=%d\n",
            unsigned(issue), operation, path, result, error);
        Serial.print(line);
        // Keep a small best-effort log. Serial remains available for absent or unwritable cards.
        constexpr int LogLimit = 16 * 1024;
        struct stat info = {};
        if (mounted && error != ENOSPC && length > 0 && length < int(sizeof(line))
            && (stat(Log, &info) == 0 ? S_ISREG(info.st_mode) && info.st_size <= LogLimit - length : errno == ENOENT)) {
            const int fd = open(Log, O_CREAT | O_WRONLY | O_APPEND, 0666);
            if (fd >= 0) {
                if (writeAll(fd, line, length)) fsync(fd);
                close(fd);
            }
        }
    }
    errno = error;
}

void Storage::reportCapture(SdIssue issue, const Note& note, const char* operation, long result, int error) const {
    report(issue, operation, Path(Temp, note.id, ".part"), result, error);
}

bool Storage::repair() {
    directories = writable = false;
    if (!mounted) return false;
    const char* const dirs[] = { Root, Recordings, Temp, Recovery, MNX_SD_ROOT "/CONFIG",
        MNX_SD_ROOT "/SYSTEM", MNX_SD_ROOT "/QUEUE", MNX_SD_ROOT "/LOGS" };
    for (const char* path : dirs) {
        struct stat status = {};
        if (stat(path, &status) == 0) {
            if (S_ISDIR(status.st_mode)) continue;
            report(SdIssue::Conflict, "stat", path, 0, ENOTDIR);
            return false;
        }
        if (errno != ENOENT || mkdir(path, 0777) != 0) {
            report(errno == ENOSPC ? SdIssue::Full : SdIssue::Directory, "verify/mkdir", path, -1, errno);
            return false;
        }
        if (stat(path, &status) != 0 || !S_ISDIR(status.st_mode)) {
            report(SdIssue::Directory, "verify directory", path, -1, errno);
            return false;
        }
    }
    directories = true;
    return probe();
}

bool Storage::probe() {
    writable = false;
    if (!directories) return false;
    const auto card = space();
    if (!card.capacity || card.free < 128 * 1024) {
        report(card.capacity ? SdIssue::Full : SdIssue::WriteTest, "free space", Temp, -1, card.capacity ? ENOSPC : EIO);
        return false;
    }
    char id[IdLength + 1];
    uint8_t randomBytes[16];
    int fd = -1;
    for (int attempt = 0; attempt < 8; ++attempt) {
        esp_fill_random(randomBytes, sizeof(randomBytes));
        uuid(id, randomBytes, 4);
        fd = open(Path(Temp, id, ".tst"), O_CREAT | O_EXCL | O_RDWR, 0666);
        if (fd >= 0 || errno != EEXIST) break;
    }
    const Path path(Temp, id, ".tst");
    if (fd < 0) {
        report(SdIssue::WriteTest, "probe open exclusive", path, fd, errno);
        return false;
    }

    uint8_t expected[WavHeaderSize];
    const uint8_t pcm[] = {0x4d, 0x4e, 0x58, 0};
    const char* operation = "probe write/sync";
    bool ok = encodeWavHeader(expected, sizeof(pcm), SampleRate)
        && writeAll(fd, expected, sizeof(expected)) && writeAll(fd, pcm, sizeof(pcm)) && fsync(fd) == 0;
    int error = ok ? 0 : errno;
    if (close(fd) != 0 && ok) {
        ok = false;
        operation = "probe close";
        error = errno;
    }
    if (ok) {
        operation = "probe reopen/read/verify";
        fd = open(path, O_RDONLY);
        uint8_t actual[WavHeaderSize + sizeof(pcm)];
        const auto count = fd < 0 ? -1 : read(fd, actual, sizeof(actual));
        ok = count == sizeof(actual) && !memcmp(actual, expected, sizeof(expected))
            && !memcmp(actual + sizeof(expected), pcm, sizeof(pcm));
        error = count < 0 ? errno : ok ? 0 : EIO;
        if (fd >= 0 && close(fd) != 0 && ok) { ok = false; error = errno; }
    }
    if (unlink(path) != 0) {
        report(SdIssue::WriteTest, "probe unlink", path, -1, errno);
        return false;
    }
    if (!ok) {
        report(SdIssue::WriteTest, operation, path, -1, error);
        return false;
    }
    writable = true;
    return true;
}

CardSpace Storage::space() const {
    if (!mounted) return {};
    CardSpace result;
    cardSpace(result.capacity, result.free);
    return result;
}

int Storage::createCapture(Note& note, const ClockStamp& stamp, StopReason& failure, uint64_t& freeBytes) {
    failure = StopReason::StorageError;
    if (!ready()) return -1;
    const auto card = space();
    if (!card.capacity) {
        report(SdIssue::WriteTest, "free space", Temp, -1, EIO);
        return -1;
    }
    freeBytes = card.free;
    if (freeBytes < 128 * 1024) {
        failure = StopReason::StorageFull;
        report(SdIssue::Full, "free space", Temp, -1, ENOSPC);
        return -1;
    }

    for (int attempt = 0; attempt < 8; ++attempt) {
        uint8_t randomBytes[16];
        esp_fill_random(randomBytes, sizeof(randomBytes));
        uuid(note.id, randomBytes, 4);
        const Path temporary(Temp, note.id, ".part");
        if (exists(Path(Recordings, note.id, ".wav")) || exists(Path(Recordings, note.id, ".json"))
            || exists(Path(Recovery, note.id, ".part")) || exists(Path(Temp, note.id, ".json"))
            || exists(Path(Temp, note.id, ".new")) || exists(Path(Temp, note.id, ".bak"))
            || exists(Path(Temp, note.id, ".del"))) continue;
        const int fd = open(temporary, O_CREAT | O_EXCL | O_RDWR, 0666);
        if (fd < 0) {
            if (errno == EEXIST) continue;
            const int error = errno;
            if (error == ENOSPC) failure = StopReason::StorageFull;
            report(error == ENOSPC ? SdIssue::Full : SdIssue::Create, "open exclusive", temporary, fd, error);
            return -1;
        }
        // Keep the exclusive descriptor. The pinned FAT VFS has no F_GETFL for fdopen().
        snprintf(note.title, sizeof(note.title), "Memo %.8s", note.id);
        safeText(note.created, sizeof(note.created), stamp.utc);
        safeText(note.zone, sizeof(note.zone), stamp.zone);
        safeText(note.quality, sizeof(note.quality), stamp.quality);
        return fd;
    }
    report(SdIssue::Create, "exclusive UUID retries", Temp, -1, EEXIST);
    return -1;
}

void Storage::discardEmptyCapture(const Note& note) const {
    if (!validId(note.id) || unlink(Path(Temp, note.id, ".part")) != 0) return;
    for (const char* ext : {".json", ".new", ".bak"}) unlink(Path(Temp, note.id, ext));
}

bool Storage::stageCapture(const Note& note) const {
    return saveMetadata(note, Temp);
}

bool Storage::saveMetadata(const Note& note, const char* dir) const {
    if (!validId(note.id)) return false;
    const Path path(dir, note.id, ".json");
    const Path pending(dir, note.id, ".new");
    const Path backup(dir, note.id, ".bak");

    JsonDocument json;
    json["schema_version"] = 1;
    json["note_id"] = note.id;
    json["device_id"] = note.originDevice[0] ? note.originDevice : device;
    json["firmware_version"] = note.originVersion[0] ? note.originVersion : Version;
    json["title"] = note.title;
    json["category"] = note.category;
    if (note.created[0]) json["created_at"] = note.created;
    else json["created_at"] = nullptr;
    json["timezone"] = note.zone;
    json["time_source"] = note.created[0] ? "device_manual" : "unknown";
    json["time_quality"] = note.quality;
    json["duration_seconds"] = double(note.bytes) / (note.rate * 2);
    json["audio_format"] = "WAV/PCM";
    json["sample_rate"] = note.rate;
    json["bit_depth"] = 16;
    json["channels"] = 1;
    json["size_bytes"] = note.size;
    json["sha256"] = note.sha;
    json["sync_status"] = FutureIntegration::noteStatus();
    if (note.hasCaptureInfo) {
        if (note.capture.trigger[0] && note.capture.mode != CaptureMode::Manual) {
            json["capture_mode"] = note.capture.mode == CaptureMode::Hold ? "hold" : "toggle";
            json["input_source"] = !strcmp(note.capture.trigger, "BTN_G0") ? "hardware_button" : "keyboard";
            json["trigger_id"] = note.capture.trigger;
        } else json["capture_mode"] = modeName(note.capture.mode);
        json["quality_profile"] = note.rate == 8000 ? "low" : note.rate == 24000 ? "high" : "normal";
        json["max_duration_seconds"] = note.capture.limit;
        json["stop_reason"] = stopName(note.capture.reason);
        json["wake_source"] = wakeName(note.capture.wake);
        json["power_profile"] = powerName(note.capture.power);
        json["led_indicator_enabled"] = note.capture.led;
    }

    // Restore the backup before reusing the pending name.
    const auto metadataError = [&](const char* operation, const char* target) {
        report(SdIssue::Metadata, operation, target, -1, errno);
        return false;
    };
    if (!exists(path) && exists(backup) && rename(backup, path) != 0)
        return metadataError("restore metadata", path);
    FILE* file = fopen(pending, "wb");
    if (!file) return metadataError("open metadata", pending);
    char data[1536];
    const size_t size = serializeJson(json, data, sizeof(data));
    if (!closeWrite(file, size > 0 && size < sizeof(data) && fwrite(data, 1, size, file) == size))
        return metadataError("write/sync/close metadata", pending);
    return replaceFile(path, pending, backup) || metadataError("publish metadata", path);
}

bool Storage::readMetadata(Note& note, const char* dir, bool recoverPending, bool publishedOnly) const {
    const Path primary(dir, note.id, ".json");
    const Path pending(dir, note.id, ".new");
    const Path backup(dir, note.id, ".bak");
    const char* const candidates[] = { primary, pending, backup };
    for (const char* path : candidates) {
        if (publishedOnly && path != primary.value) return false;
        JsonDocument json;
        if (!loadJson(path, json) || (json["schema_version"] | 0) != 1
            || strcmp(json["note_id"] | "", note.id) != 0) continue;
        safeText(note.title, sizeof(note.title), json["title"] | note.title);
        safeText(note.category, sizeof(note.category), json["category"] | "");
        safeText(note.created, sizeof(note.created), json["created_at"] | "");
        safeText(note.zone, sizeof(note.zone), json["timezone"] | "UTC");
        safeText(note.quality, sizeof(note.quality), json["time_quality"] | "unknown");
        safeText(note.originDevice, sizeof(note.originDevice), json["device_id"] | "");
        safeText(note.originVersion, sizeof(note.originVersion), json["firmware_version"] | "");
        note.hasCaptureInfo = json["capture_mode"].is<const char*>();
        if (note.hasCaptureInfo) {
            for (auto mode : {CaptureMode::Manual, CaptureMode::Hold, CaptureMode::Toggle})
                if (!strcmp(modeName(mode), json["capture_mode"] | "")) note.capture.mode = mode;
            const char* mode = json["capture_mode"] | "";
            if (!strcmp(mode, "hold") || !strcmp(mode, "toggle")) {
                note.capture.mode = !strcmp(mode, "hold") ? CaptureMode::Hold : CaptureMode::Toggle;
                safeText(note.capture.trigger, sizeof(note.capture.trigger), json["trigger_id"] | "");
            }
            for (unsigned i = 0; i <= unsigned(StopReason::FormatLimit); ++i)
                if (!strcmp(stopName(StopReason(i)), json["stop_reason"] | "")) note.capture.reason = StopReason(i);
            for (auto wake : {WakeSource::Awake, WakeSource::DisplayOff, WakeSource::PowerSave})
                if (!strcmp(wakeName(wake), json["wake_source"] | "")) note.capture.wake = wake;
            for (auto power : {PowerProfile::Performance, PowerProfile::Balanced, PowerProfile::PowerSave})
                if (!strcmp(powerName(power), json["power_profile"] | "")) note.capture.power = power;
            note.capture.limit = json["max_duration_seconds"] | 0u;
            if (note.capture.limit > MaxCustomSeconds) note.capture.limit = 0;
            note.capture.led = json["led_indicator_enabled"] | false;
        }
        const char* digest = json["sha256"] | "";
        if (strlen(digest) == 64 && strspn(digest, "0123456789abcdef") == 64)
            strcpy(note.sha, digest);
        if (recoverPending && path != primary.value && !exists(primary)) rename(path, primary);
        return true;
    }
    return false;
}

bool Storage::publishCapture(Note& note) const {
    const Path wav(Recordings, note.id, ".wav");
    const Path pending(Temp, note.id, ".part");
    const bool collision = exists(wav);
    if (collision || rename(pending, wav) != 0) {
        report(SdIssue::Finalize, "publish WAV", wav, -1, collision ? EEXIST : errno);
        return false;
    }
    if (!measure(note)) {
        report(SdIssue::Finalize, "validate/hash WAV", wav, -1, errno);
        return false;
    }
    if (!saveMetadata(note, Recordings)) return false;
    for (const char* ext : {".json", ".new", ".bak"}) unlink(Path(Temp, note.id, ext));
    return true;
}

FILE* Storage::openNote(const char* id, WavInfo& info) const {
    if (!mounted || !validId(id)) return nullptr;
    FILE* file = fopen(Path(Recordings, id, ".wav"), "rb");
    if (file && !readWav(file, info)) {
        fclose(file);
        return nullptr;
    }
    return file;
}

FILE* Storage::openPublishedNote(const char* id, Note& note) const {
    if (!mounted || !validId(id)) return nullptr;
    note = {};
    strcpy(note.id, id);
    if (!readMetadata(note, Recordings, false, true) || !note.sha[0]) return nullptr;
    WavInfo wav;
    auto* file = openNote(id, wav);
    if (file) {
        note.rate = wav.rate;
        note.bytes = wav.bytes;
        if (fseek(file, 0, SEEK_END) == 0) note.size = ftell(file);
        rewind(file);
    }
    return file;
}

size_t Storage::locate(const char* wanted, size_t fallback) const {
    DIR* dir = mounted ? opendir(Recordings) : nullptr;
    if (!dir) return 0;
    size_t at = 0;
    while (const auto* e = readdir(dir)) {
        char id[IdLength + 1];
        if (!entryId(*e, ".wav", id)) continue;
        if (!strcmp(id, wanted)) { closedir(dir); return at; }
        ++at;
    }
    closedir(dir);
    return fallback < at ? fallback : at ? at - 1 : 0;
}

LibraryPage Storage::page(size_t offset) const {
    LibraryPage page;
    page.start = offset;
    if (!mounted) return page;
    DIR* dir = opendir(Recordings);
    if (!dir) return page;
    while (const auto* entry = readdir(dir)) {
        char id[IdLength + 1];
        if (!entryId(*entry, ".wav", id)) continue;
        if (page.total++ < offset || page.count >= PageSize) continue;
        Note& note = page.entries[page.count++];
        strcpy(note.id, id);
        snprintf(note.title, sizeof(note.title), "Memo %.8s", id);
        readMetadata(note, Recordings);
        WavInfo wav;
        if (FILE* file = openNote(id, wav)) {
            note.bytes = wav.bytes;
            note.rate = wav.rate;
            if (fseek(file, 0, SEEK_END) == 0) note.size = ftell(file);
            fclose(file);
        }
    }
    closedir(dir);
    return page;
}

bool Storage::edit(Note& note) const {
    return mounted && validId(note.id) && exists(Path(Recordings, note.id, ".wav"))
        && (note.sha[0] || measure(note)) && saveMetadata(note, Recordings);
}

bool Storage::erase(const char* id) const {
    if (!mounted || !validId(id)) return false;
    const Path tombstone(Temp, id, ".del");
    if (exists(tombstone) || rename(Path(Recordings, id, ".wav"), tombstone) != 0) return false;
    for (const char* ext : {".json", ".new", ".bak"}) {
        const Path path(Recordings, id, ext);
        if (exists(path) && unlink(path) != 0) return false;
        const Path journal(Temp, id, ext);
        if (exists(journal) && unlink(journal) != 0) return false;
    }
    return unlink(tombstone) == 0;
}

bool Storage::measure(Note& note) const {
    WavInfo info;
    FILE* file = openNote(note.id, info);
    if (!file) return false;
    if (fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return false;
    }
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    int status = mbedtls_sha256_starts_ret(&sha, 0);
    uint8_t block[4096];
    uint32_t size = 0;
    while (!status) {
        const auto count = fread(block, 1, sizeof(block), file);
        if (!count) break;
        status = mbedtls_sha256_update_ret(&sha, block, count);
        size += count;
        if (size % 65536 == 0) vTaskDelay(1);
    }
    uint8_t digest[32];
    const bool success = !status && !ferror(file) && size >= info.offset + info.bytes
        && mbedtls_sha256_finish_ret(&sha, digest) == 0;
    mbedtls_sha256_free(&sha);
    fclose(file);
    if (!success) return false;
    for (size_t i = 0; i < sizeof(digest); ++i) snprintf(note.sha + 2 * i, 3, "%02x", digest[i]);
    note.bytes = info.bytes;
    note.rate = info.rate;
    note.size = size;
    return true;
}

bool Storage::recoverPart(const char* id) const {
    const Path pending(Temp, id, ".part");
    FILE* file = fopen(pending, "r+b");
    if (!file) return false;
    const auto rate = captureHeaderRate(file);
    const long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    const bool plausible = rate && length > WavHeaderSize + 1
        && uint64_t(length) <= uint64_t(MaxPcmBytes) + WavHeaderSize;
    const uint32_t bytes = plausible ? (length - WavHeaderSize) & ~1u : 0;
    const bool ready = closeWrite(file, plausible && ftruncate(fileno(file), bytes + WavHeaderSize) == 0
        && writeWavHeader(file, bytes, rate));
    if (!ready || exists(Path(Recordings, id, ".wav"))) {
        const Path quarantine(Recovery, id, ".part");
        if (length >= 0 && !exists(quarantine)) rename(pending, quarantine);
        report(SdIssue::Recovery, "recover/quarantine WAV", pending, length, length < 0 ? errno : 0);
        return false;
    }
    Note note;
    strcpy(note.id, id);
    snprintf(note.title, sizeof(note.title), "Recovered %.8s", id);
    readMetadata(note, Temp, true);
    note.hasCaptureInfo = true;
    if (note.capture.reason != StopReason::StorageFull) note.capture.reason = StopReason::Recovered;
    return publishCapture(note);
}

size_t Storage::recover(bool full) const {
    if (!mounted) return 0;
    size_t recovered = 0;
    if (DIR* dir = opendir(Temp)) {
        while (const auto* entry = readdir(dir)) {
            char id[IdLength + 1];
            if (entryId(*entry, ".part", id)) {
                if (recoverPart(id)) ++recovered;
            } else if (entryId(*entry, ".json", id)
                && !exists(Path(Temp, id, ".part")) && !exists(Path(Temp, id, ".del"))) {
                Note note;
                strcpy(note.id, id);
                const Path journal(Temp, id, ".json");
                if (exists(Path(Recordings, id, ".wav"))) {
                    readMetadata(note, Recordings, true);
                    if (note.sha[0]) {
                        unlink(journal);
                    } else {
                        snprintf(note.title, sizeof(note.title), "Recovered %.8s", id);
                        readMetadata(note, Temp);
                        if (note.hasCaptureInfo && note.capture.reason == StopReason::None)
                            note.capture.reason = StopReason::Recovered;
                        if (measure(note) && saveMetadata(note, Recordings)) {
                            unlink(journal);
                            ++recovered;
                        }
                    }
                } else if (exists(Path(Recovery, id, ".part")) && !exists(Path(Recovery, id, ".json"))) {
                    rename(journal, Path(Recovery, id, ".json"));
                }
            } else if (entryId(*entry, ".del", id) && !exists(Path(Recordings, id, ".wav"))) {
                bool removed = true;
                for (const char* ext : {".json", ".new", ".bak"}) {
                    const Path path(Recordings, id, ext);
                    if (exists(path) && unlink(path) != 0) removed = false;
                    const Path journal(Temp, id, ext);
                    if (exists(journal) && unlink(journal) != 0) removed = false;
                }
                if (removed) unlink(Path(Temp, id, ".del"));
            }
            delay(1);
        }
        closedir(dir);
    }
    if (DIR* dir = full ? opendir(Recordings) : nullptr) {
        while (const auto* entry = readdir(dir)) {
            Note note;
            if (!entryId(*entry, ".wav", note.id)) continue;
            snprintf(note.title, sizeof(note.title), "Recovered %.8s", note.id);
            readMetadata(note, Recordings, true);
            if (!note.sha[0] && measure(note) && saveMetadata(note, Recordings)) ++recovered;
            delay(1);
        }
        closedir(dir);
    }
    return recovered;
}

}
