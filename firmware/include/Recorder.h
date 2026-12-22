#pragma once

#include "Storage.h"
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

namespace mnx {

enum class RecordState { Idle, Preparing, Recording, Paused, Saving, Saved, Error };
enum class RecordIssue { None, Storage, Microphone, AudioGap, Empty };

struct RecordingView {
    uint32_t bytes = 0;
    uint32_t dropped = 0;
    uint32_t startedMs = 0;
    bool started = false;
    uint32_t firstBlockMs = 0;
    bool hasFirstBlock = false;
    uint8_t level = 0;
    uint8_t waveform[44] = {};
    char label[18] = {};
};

class Recorder {
public:
    explicit Recorder(Storage& store) : storage(store) {}
    bool start(const ClockStamp& stamp, uint32_t rate, const CaptureInfo& info);
    void pause(bool paused);
    void stop(StopReason reason = StopReason::Manual);
    RecordState state() const;
    StopReason reason() const { return stopReason.load(); }
    RecordIssue issue() const { return failure.load(); }
    RecordingView view();

private:
    static constexpr int Blocks = 16;
    static constexpr size_t Samples = 512;
    enum class Request { Run, Pause, Stop };
    Storage& storage;
    QueueHandle_t available = nullptr;
    QueueHandle_t ready = nullptr;
    int16_t block[Blocks][Samples];
    ClockStamp timestamp;
    CaptureInfo captureInfo;
    uint32_t sampleRateHz = SampleRate;
    std::atomic<StopReason> stopReason{StopReason::None};
    std::atomic<uint32_t> stopBytes{MaxPcmBytes};
    std::atomic<RecordState> status{RecordState::Idle};
    std::atomic<Request> request{Request::Stop};
    std::atomic<bool> producerDone{false};
    std::atomic<bool> producerFailed{false};
    std::atomic<RecordIssue> failure{RecordIssue::None};
    std::atomic<uint32_t> dropped{0};
    portMUX_TYPE viewLock = portMUX_INITIALIZER_UNLOCKED;
    uint64_t captureStartedUs = 0;
    RecordingView display;

    static void writerEntry(void* context);
    static void captureEntry(void* context);
    void writeRecording();
    void capture();
    void publishBlock(uint8_t index, uint32_t bytes);
};

}
