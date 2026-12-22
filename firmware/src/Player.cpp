#include "Player.h"
#include "Hal.h"
#include "Radio.h"
#include "UsbAudio.h"
#include <algorithm>
#include <cstring>
#include <new>
#include <strings.h>

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#include "vendor/minimp3.h"

namespace mnx {
namespace {
uint32_t tagSize(const uint8_t* p, bool sync) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) {
        if (sync && p[i] > 127) return UINT32_MAX;
        v = (v << (sync ? 7 : 8)) | p[i];
    }
    return v;
}

// Seek over artwork. Only inspect a bounded prefix of known text frames.
bool readTags(FILE* f, uint32_t length, MmxTrack& t, uint32_t& start) {
    musicMetadata(f, length, t);
    uint8_t h[10], text[128];
    if (fread(h, 1, 10, f) != 10) return false;
    if (memcmp(h, "ID3", 3)) return !fseek(f, 0, SEEK_SET);
    const auto size = tagSize(h+6, true);
    if (size >= length - 10) return false;
    start = size + 10;
    const bool v4 = h[3] == 4;
    if ((v4 || h[3] == 3) && !(h[5] & 0xc0)) {
        uint32_t at = 10;
        for (int i = 0; i < 48 && start - at >= 10; ++i) {
            if (fseek(f, at, SEEK_SET) || fread(h, 1, 10, f) != 10 || !h[0]) break;
            at += 10;
            const auto bytes = tagSize(h+4, v4);
            if (!bytes || bytes > start - at) break;
            at += bytes;
            char* out = !memcmp(h, "TIT2", 4) ? t.title : !memcmp(h, "TPE1", 4) ? t.artist :
                        !memcmp(h, "TALB", 4) ? t.album : nullptr;
            if (!out || h[9]) continue;
            const auto n = fread(text, 1, std::min<size_t>(bytes, sizeof(text)), f);
            if (n < 2 || text[0] > 3) continue;
            const bool wide = text[0] == 1 || text[0] == 2;
            const bool bom = wide && n >= 3 && ((text[1]==255 && text[2]==254) || (text[1]==254 && text[2]==255));
            unsigned j = 0;
            for (size_t k = bom ? 3 : 1; k + wide < n && j < 30; k += wide ? 2 : 1) {
                unsigned c = text[k];
                if (wide) c = bom && text[1] == 255 ? c + text[k+1]*256 : c*256 + text[k+1];
                if (!c) break;
                if (text[0]==3 && (c & 192)==128) continue;
                out[j++] = c >= 32 && c <= 126 ? char(c) : '?';
            }
            if (j) out[j] = 0;
        }
    }
    return !fseek(f, start, SEEK_SET);
}

void mono(int16_t* out, const int16_t* in, unsigned samples) {
    for (unsigned i = 0; i < samples; ++i) out[i] = (int(in[i*2]) + in[i*2+1]) / 2;
}
}

struct Mp3Stream {
    mp3dec_t decoder{};
    mp3dec_scratch_t work;
    int16_t pcm[2304];
    uint8_t data[4096];
    uint32_t used = 0, length = 0;
    unsigned skipped = 0;
    static constexpr int Wait = -2;
    unsigned first = 0, pending = 0, sourceChannels = 1;
    struct Mark { uint32_t pos, offset; };
    Mark marks[32]{};
    unsigned nextMark = 0;
    uint32_t cursor = 0, target = 0, lastMark = 0;
    bool seeking = false;

    bool seek(FILE* file, const WavInfo& wav, uint32_t pos) {
        // Keep enough preceding frames to rebuild the MP3 bit reservoir and synthesis state.
        uint32_t warm = pos > 32768 ? pos - 32768 : 0;
        Mark from{0,wav.offset};
        for (const auto& m : marks)
            if (m.pos > from.pos && m.pos <= warm) from=m;
        if (!(seeking && cursor >= from.pos && cursor <= warm)) {
            if (fseek(file, from.offset, SEEK_SET)) return false;
            mp3dec_init(&decoder);
            used = pending = first = 0;
            cursor = lastMark = from.pos;
        }
        target = pos;
        seeking = cursor < target;
        return true;
    }

    int frame(FILE* f, WavInfo& wav, unsigned& bitrate, radio::Ring* live, bool headersOnly=false) {
        for (int i = 0; i < 4; ++i) {
            if (live) {
                used += live->read(data+used,sizeof(data)-used);
                if (used<3072) return Wait;
            } else {
                used += fread(data+used, 1, sizeof(data)-used, f);
                if (ferror(f)) return -1;
            }
            if (!used || (used == 128 && !memcmp(data,"TAG",3))) return 0;
            mp3dec_frame_info_t info{};
            int samples = mp3dec_decode_frame(&decoder, data, used, headersOnly ? nullptr : pcm, &info, &work);
            if (info.frame_bytes <= 0 || unsigned(info.frame_bytes) > used) return -1;
            // MPEG audio frame count when a Xing / Info header is present.
            uint32_t frames = 0;
            if (!wav.rate && samples && info.frame_offset >= 0 && info.frame_offset + 4 <= info.frame_bytes) {
                const auto* hdr = data + info.frame_offset;
                const bool monoFrame = info.channels == 1;
                const int side = (hdr[1] & 24) == 24 ? (monoFrame ? 17 : 32) : (monoFrame ? 9 : 17);
                const int at = info.frame_offset + 4 + side;
                if (at + 12 <= info.frame_bytes && (data[at+7] & 1)
                    && (!memcmp(data+at,"Xing",4) || !memcmp(data+at,"Info",4)))
                    frames = tagSize(data+at+8, false);
            }
            unsigned consumed=info.frame_bytes;
            if (live && !info.hz) {
                // Keep a possible frame split over the next read.
                consumed=std::min(consumed,used-1441);
                skipped+=consumed;
                if (skipped>65536) return -1;
            }
            if (!live && info.hz && cursor - lastMark >= wav.rate * 6 && wav.rate) {
                const long after = ftell(f);
                if (after >= long(used)) {
                    marks[nextMark++ % 32] = {cursor, uint32_t(after-used+info.frame_offset)};
                    lastMark = cursor;
                }
            }
            // An independently opened seek point can need previous reservoir bytes.
            if (seeking && !samples && info.layer == 3 && info.hz) {
                samples = hdr_frame_samples(data + info.frame_offset);
                memset(pcm, 0, samples * info.channels * sizeof(*pcm));
            }
            used -= consumed;
            memmove(data, data + consumed, used);
            if (!samples) {
                if (!info.hz && !live) return -1;
                continue;
            }
            if (info.layer != 3 || !info.bitrate_kbps || (wav.rate && wav.rate != unsigned(info.hz))) return -1;
            bitrate = info.bitrate_kbps;
            skipped=0;
            if (!wav.rate) {
                wav.rate = info.hz;
                if (!live) {
                    const auto estimate = frames && frames <= length/24 ? uint64_t(frames) * samples * 2
                        : uint64_t(length - wav.offset) * wav.rate * 16 / (1000 * bitrate);
                    wav.bytes = std::min<uint64_t>(estimate, UINT32_MAX);
                }
            }
            sourceChannels = info.channels;
            if (!live) cursor += samples * 2;
            return samples;
        }
        return live ? Wait : -1;
    }

    // Bound SD and decoder work per UI tick, including long VBR seeks.
    int advance(FILE* f, WavInfo& wav, unsigned& bitrate) {
        for (int i=0; seeking && i<24; ++i) {
            uint32_t at = cursor;
            int samples = frame(f, wav, bitrate, nullptr, target-at > 32768);
            if (samples <= 0) { seeking=false; return samples; }
            if (cursor >= target) {
                first = (target-at)/2;
                pending = unsigned(samples)-first;
                seeking = false;
            }
        }
        return seeking ? Wait : 1;
    }

    int decode(FILE* f, int16_t* out, WavInfo& wav, unsigned& bitrate,
               radio::Ring* live, bool stereo, uint8_t& channels) {
        if (!pending) {
            int samples=frame(f,wav,bitrate,live);
            if (samples<=0) return samples;
            first=0; pending=samples;
        }
        channels = stereo ? sourceChannels : 1;
        unsigned n=std::min(pending,1152u/channels);
        const int16_t* src=pcm+first*sourceChannels;
        if (channels == 1 && sourceChannels == 2) mono(out,src,n);
        else memcpy(out,src,n*channels*sizeof(*out));
        first+=n; pending-=n;
        return n*2;
    }
};

bool Player::openMusic(const char* path) {
    close();
    uint32_t length;
    error = "Cannot read file";
    if (!storage.ready() || !mmxRegular(path, &length) || !(file = fopen(path, "rb"))) return false;
    auto* slash = strrchr(path, '/');
    snprintf(track.title, sizeof(track.title), "%.63s", slash ? slash + 1 : path);
    const auto* ext = strrchr(path, '.');
    if (ext && !strcasecmp(ext, ".mp3")) {
        track.format = MmxFormat::Mp3;
        error = "Invalid MP3 tags";
        if (!readTags(file, length, track, wav.offset)) { close(); return false; }
        error = "No decoder memory";
        mp3 = new(std::nothrow) Mp3Stream;
        if (!mp3) { close(); return false; }
        mp3->length = length;
    } else {
        track.format = MmxFormat::Wav;
        error = "Need 16-bit PCM WAV";
        if (!readWav(file, wav, &channels)) { close(); return false; }
        kbps = wav.rate * 16 * channels / 1000;
    }
    for (char* field : {track.title,track.artist,track.album})
        for (; *field; ++field) if (uint8_t(*field) >= 127 || *field < 32) *field = '?';
    return start();
}

bool Player::open(const char* id) {
    close();
    file = storage.openNote(id, wav);
    return start();
}

bool Player::openRadio(radio::Ring& input) {
    close();
    error="No decoder memory";
    mp3=new(std::nothrow) Mp3Stream;
    if (!mp3) return false;
    live=&input;
    if (start()) return true;
    close();
    return false;
}

bool Player::beginOutput() {
    return usb ? usbAudio::start() : M5Cardputer.Speaker.begin();
}

void Player::stopOutput() {
    if (usb) usbAudio::stop();
    else M5Cardputer.Speaker.end();
}

bool Player::submit(unsigned slot) {
    unsigned frames=sizes[slot]/2;
    return usb ? usbAudio::queue(audio[slot],frames,wav.rate,outputChannels[slot])
               : M5Cardputer.Speaker.playRaw(audio[slot],frames,wav.rate,false,1,Channel);
}

bool Player::start() {
    usb=usbAudio::selected();
    error = usb ? "USB headphones unavailable" : "Speaker unavailable";
    if ((!file && !live) || !beginOutput()) {
        close();
        status = PlayState::Error;
        return false;
    }
    status = PlayState::Playing;
    tick();
    return status == PlayState::Playing;
}

void Player::close() {
    if (file || live) stopOutput();
    if (file) {
        fclose(file);
        file = nullptr;
    }
    delete mp3;
    mp3 = nullptr;
    live = nullptr;
    track = {};
    channels = 1;
    drain = false;
    wav = {};
    head = count = 0;
    queued = rendered = kbps = 0;
    status = PlayState::Closed;
}

void Player::collect() {
    const unsigned outstanding = usb ? usbAudio::outstanding() : M5Cardputer.Speaker.isPlaying(Channel);
    while (count > outstanding) {
        rendered += sizes[head];
        head = (head + 1) % 3;
        --count;
    }
}

void Player::tick() {
    if (mp3 && mp3->seeking && (status == PlayState::Playing || status == PlayState::Paused)) {
        int result=mp3->advance(file,wav,kbps);
        if (result==Mp3Stream::Wait) return;
        if (!result) { rendered=queued=wav.bytes=mp3->cursor; status=PlayState::Finished; return; }
        if (result<0 || (status==PlayState::Playing && !beginOutput())) { status=PlayState::Error; return; }
    }
    if (status != PlayState::Playing) return;
    if (usb && !usbAudio::active()) {
        error="USB audio disconnected";
        stopOutput();
        status=PlayState::Error; return;
    }
    collect();
    while (count < 2 && (mp3 ? !drain : queued < wav.bytes)) {
        const auto index = (head + count) % 3;
        auto* out = audio[index];
        int bytes;
        if (mp3) {
            bytes = mp3->decode(file, out, wav, kbps, live, usb, outputChannels[index]);
            if (bytes==Mp3Stream::Wait) break;
            if (bytes == 0 && queued) { drain = true; wav.bytes = queued; break; }
        } else {
            bytes = std::min<uint32_t>(wav.bytes - queued, sizeof(audio[index])/channels);
            if (fread(out, channels, bytes, file) != size_t(bytes)) bytes = -1;
            else if (!usb && channels == 2) mono(out, out, bytes / 2);
            outputChannels[index] = usb ? channels : 1;
        }
        sizes[index] = bytes;
        if (bytes <= 0 || UINT32_MAX - queued < unsigned(bytes)
            || !submit(index)) {
            error = file && ferror(file) ? "SD read failed" : bytes <= 0 ? "Invalid audio stream" : "Audio output error";
            stopOutput();
            status = PlayState::Error;
            return;
        }
        ++count;
        if (!live) queued += bytes;
    }
    if (!live && !count && queued == wav.bytes && (!mp3 || drain) && (!usb || usbAudio::drained())) {
        if (usb) stopOutput();
        status = PlayState::Finished;
    }
}

bool Player::reposition(uint32_t bytes) {
    stopOutput();
    head = count = 0;
    rendered = queued = bytes;
    drain=false;
    if (mp3 ? mp3->seek(file,wav,bytes) : !fseek(file,wav.offset+bytes*channels,SEEK_SET)) return true;
    status = PlayState::Error;
    return false;
}

void Player::toggle() {
    if (live) return;
    if (mp3 && mp3->seeking) {
        status=status==PlayState::Playing ? PlayState::Paused : PlayState::Playing;
        return;
    }
    if (status == PlayState::Playing) {
        collect();
        stopOutput();
        status = PlayState::Paused;
    } else if (status == PlayState::Paused || status == PlayState::Finished) {
        if (status == PlayState::Finished && !reposition(0)) return;
        if (!beginOutput()) { status = PlayState::Error; return; }
        for (int i = 0; i < count; ++i) {
            int j = (head + i) % 3;
            if (!submit(j)) {
                stopOutput();
                status = PlayState::Error;
                return;
            }
        }
        status = PlayState::Playing;
        tick();
    }
}

void Player::seek(int seconds) {
    if (live || !wav.rate || (status != PlayState::Playing && status != PlayState::Paused && status != PlayState::Finished))
        return;
    const auto before = status;
    if (before == PlayState::Playing) collect();
    const int64_t target = std::max<int64_t>(0, std::min<int64_t>(mp3 ? UINT32_MAX-1u : wav.bytes,
        int64_t(rendered) + int64_t(seconds) * wav.rate * 2));
    if (!reposition(target)) return;
    if (!mp3 && target == wav.bytes) status = PlayState::Finished;
    else if (before != PlayState::Playing) status = PlayState::Paused;
    else if (!mp3 || !mp3->seeking) {
        if (!beginOutput()) status=PlayState::Error;
        else tick();
    }
}

}
