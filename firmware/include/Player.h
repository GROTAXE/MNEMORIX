#pragma once

#include "Storage.h"
#include "Library.h"

namespace mnx {
namespace radio { struct Ring; }

enum class PlayState { Closed, Playing, Paused, Finished, Error };

struct Mp3Stream;
class Player {
public:
    explicit Player(Storage& store) : storage(store) {}
    bool open(const char* id);
    bool openMusic(const char* path);
    bool openRadio(radio::Ring&);
    MmxTrack track;
    const char* error = "Invalid audio or SD error";
    unsigned kbps = 0;
    unsigned buffers() const { return count; }
    void close();
    void tick();
    void toggle();
    void seek(int seconds);
    PlayState state() const { return status; }
    uint32_t position() const { return rendered; }
    uint32_t rate() const { return wav.rate; }
    uint32_t length() const { return wav.bytes; }

private:
    static constexpr int Channel = 0;
    static constexpr size_t Samples = 1152;
    Mp3Stream* mp3 = nullptr;
    radio::Ring* live = nullptr;
    uint8_t channels = 1;
    bool usb = false;
    uint8_t outputChannels[3] = {};
    bool start();
    bool beginOutput();
    void stopOutput();
    bool submit(unsigned slot);
    bool drain = false;
    Storage& storage;
    FILE* file = nullptr;
    WavInfo wav;
    PlayState status = PlayState::Closed;
    int16_t audio[3][Samples];
    uint32_t sizes[3] = {};
    uint32_t queued = 0, rendered = 0;
    uint8_t head = 0, count = 0;
    void collect();
    bool reposition(uint32_t bytes);
};

}
