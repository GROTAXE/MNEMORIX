#include "Recorder.h"
#include "Hal.h"
#include "QuickCapture.h"
#include <esp_timer.h>

#include <algorithm>
#include <unistd.h>

namespace mnx {

bool Recorder::start(const ClockStamp& stamp, uint32_t rate, const CaptureInfo& info) {
    if (!supportedRate(rate)) return false;
    if (state() != RecordState::Idle && state() != RecordState::Saved && state() != RecordState::Error)
        return false;
    if (!available) available = xQueueCreate(Blocks, sizeof(uint8_t));
    if (!ready) ready = xQueueCreate(Blocks, sizeof(uint8_t));
    if (!available || !ready || !storage.ready()) return false;
    xQueueReset(available);
    xQueueReset(ready);
    for (uint8_t i = 0; i < Blocks; ++i) xQueueSend(available, &i, 0);
    timestamp = stamp;
    captureInfo = info;
    sampleRateHz = rate;
    stopReason = StopReason::None;
    stopBytes = MaxPcmBytes;
    dropped = 0;
    producerDone = false;
    producerFailed = false;
    failure = RecordIssue::None;
    portENTER_CRITICAL(&viewLock);
    display = {};
    captureStartedUs = 0;
    portEXIT_CRITICAL(&viewLock);
    request = Request::Run;
    status = RecordState::Preparing;
    if (xTaskCreatePinnedToCore(writerEntry, "mnx_writer", 12288, this, 2, nullptr, 0) != pdPASS) {
        status = RecordState::Error;
        return false;
    }
    return true;
}

void Recorder::pause(bool paused) {
    if (state() != RecordState::Recording && state() != RecordState::Paused) return;
    auto expected = paused ? Request::Run : Request::Pause;
    request.compare_exchange_strong(expected, paused ? Request::Pause : Request::Run);
}

RecordState Recorder::state() const {
    const auto current = status.load();
    if (request == Request::Stop && (current == RecordState::Preparing
        || current == RecordState::Recording || current == RecordState::Paused)) return RecordState::Saving;
    return current;
}

void Recorder::stop(StopReason reason) {
    const auto current = status.load();
    if (current == RecordState::Preparing || current == RecordState::Recording || current == RecordState::Paused) {
        auto expected = StopReason::None;
        if (stopReason.compare_exchange_strong(expected, reason) && captureInfo.mode != CaptureMode::Manual
            && reason != StopReason::Limit) {
            portENTER_CRITICAL(&viewLock);
            const auto firstUs = captureStartedUs;
            portEXIT_CRITICAL(&viewLock);
            stopBytes = captureBytesAtStop(firstUs, esp_timer_get_time(), sampleRateHz);
        }
        request = Request::Stop;
    }
}

RecordingView Recorder::view() {
    portENTER_CRITICAL(&viewLock);
    RecordingView snapshot = display;
    portEXIT_CRITICAL(&viewLock);
    snapshot.dropped = dropped.load();
    return snapshot;
}

void Recorder::writerEntry(void* context) {
    static_cast<Recorder*>(context)->writeRecording();
    vTaskDelete(nullptr);
}

void Recorder::captureEntry(void* context) {
    auto& recorder = *static_cast<Recorder*>(context);
    recorder.capture();
    recorder.producerDone = true;
    vTaskDelete(nullptr);
}

void Recorder::publishBlock(uint8_t index, uint32_t bytes) {
    int peak = 0;
    for (int16_t sample : block[index]) peak = std::max(peak, abs(int(sample)));
    const uint8_t level = std::min(255, int(sqrtf(peak / 32768.0f) * 255));
    portENTER_CRITICAL(&viewLock);
    memmove(display.waveform, display.waveform + 1, sizeof(display.waveform) - 1);
    display.waveform[sizeof(display.waveform) - 1] = level;
    display.level = level;
    display.bytes = bytes;
    portEXIT_CRITICAL(&viewLock);
}

void Recorder::writeRecording() {
    Note note;
    note.rate = sampleRateHz;
    note.capture = captureInfo;
    note.hasCaptureInfo = true;
    StopReason creationFailure;
    uint64_t freeBytes = 0;
    const int fd = storage.createCapture(note, timestamp, creationFailure, freeBytes);
    if (fd < 0) {
        stopReason = creationFailure;
        failure = RecordIssue::Storage;
        status = RecordState::Error;
        return;
    }
    char filename[sizeof(display.label)] = {};
    snprintf(filename, sizeof(filename), "%.8s.WAV", note.id);
    portENTER_CRITICAL(&viewLock);
    memcpy(display.label, filename, sizeof(filename));
    portEXIT_CRITICAL(&viewLock);
    uint32_t bytes = 0, committed = 0;
    constexpr uint32_t ReserveBytes = 96 * 1024;
    uint64_t ceiling = freeBytes - ReserveBytes;
    StopReason ceilingReason = StopReason::StorageFull;
    if (ceiling > MaxPcmBytes) {
        ceiling = MaxPcmBytes;
        ceilingReason = StopReason::FormatLimit;
    }
    const auto limitBytes = uint64_t(captureInfo.limit) * sampleRateHz * 2;
    if (limitBytes && limitBytes <= ceiling) {
        ceiling = limitBytes;
        ceilingReason = StopReason::Limit;
    }
    ceiling &= ~uint64_t(1);
    bool storageFailed = false;
    uint8_t wavHeader[WavHeaderSize];
    const bool header = encodeWavHeader(wavHeader, 0, sampleRateHz)
        && writeAll(fd, wavHeader, sizeof(wavHeader)) && fsync(fd) == 0;
    if (!header) storage.reportCapture(SdIssue::Header, note, "write/sync WAV header", -1, errno);
    const bool metadata = header && storage.stageCapture(note);
    if (!metadata || request == Request::Stop
        || xTaskCreatePinnedToCore(captureEntry, "mnx_capture", 4096, this, 3, nullptr, 0) != pdPASS) {
        if (!metadata) {
            failure = RecordIssue::Storage;
            stopReason = StopReason::StorageError;
        } else if (request == Request::Stop) {
            failure = RecordIssue::Empty;
        } else {
            failure = RecordIssue::Microphone;
            stopReason = StopReason::AudioError;
        }
        if (close(fd) == 0 && header) storage.discardEmptyCapture(note);
        status = RecordState::Error;
        return;
    }

    for (;;) {
        uint8_t index;
        if (xQueueReceive(ready, &index, pdMS_TO_TICKS(20)) == pdPASS) {
            const auto writable = std::min<uint64_t>(ceiling, stopBytes.load());
            if (!storageFailed && bytes < writable) {
                const auto count = std::min<uint64_t>(writable - bytes, sizeof(block[index]));
                errno = 0;
                if (!writeAll(fd, block[index], count)) {
                    storage.reportCapture(SdIssue::Data, note, "write PCM", -1, errno);
                    storageFailed = true;
                    stopReason = errno == ENOSPC ? StopReason::StorageFull : StopReason::StorageError;
                    request = Request::Stop;
                } else {
                    bytes += count;
                    publishBlock(index, bytes);
                    if (bytes == ceiling) {
                        stopReason = ceilingReason;
                        request = Request::Stop;
                    }
                    if (bytes - committed >= sampleRateHz * 4) {
                        if (fsync(fd) == 0) committed = bytes;
                        else {
                            storage.reportCapture(SdIssue::Data, note, "sync PCM", -1, errno);
                            storageFailed = true;
                            stopReason = errno == ENOSPC ? StopReason::StorageFull : StopReason::StorageError;
                            request = Request::Stop;
                        }
                    }
                }
            }
            xQueueSend(available, &index, 0);
        } else if (producerDone) {
            break;
        }
    }

    status = RecordState::Saving;
    if (producerFailed || (dropped && stopReason == StopReason::None)) stopReason = StopReason::AudioError;
    note.capture.reason = reason();
    // Keep an ambiguous or failed write in TEMP for the next recovery scan.
    const bool finalized = !storageFailed && bytes && encodeWavHeader(wavHeader, bytes, sampleRateHz)
        && lseek(fd, 0, SEEK_SET) == 0 && writeAll(fd, wavHeader, sizeof(wavHeader)) && fsync(fd) == 0;
    if (bytes && !finalized && !storageFailed)
        storage.reportCapture(SdIssue::Finalize, note, "rewrite/sync WAV header", -1, errno);
    const bool closed = close(fd) == 0;
    if (!closed && !storageFailed) storage.reportCapture(SdIssue::Finalize, note, "close WAV", -1, errno);
    if (storageFailed && closed && note.capture.reason == StopReason::StorageFull) storage.stageCapture(note);
    const bool published = finalized && closed && storage.stageCapture(note) && storage.publishCapture(note);
    if (storageFailed || (bytes && !published)) failure = RecordIssue::Storage;
    else if (producerFailed && failure == RecordIssue::None) failure = RecordIssue::Microphone;
    else if (!bytes) failure = RecordIssue::Empty;
    if (!bytes && closed && !storageFailed) storage.discardEmptyCapture(note);
    status = published ? RecordState::Saved : RecordState::Error;
}

void Recorder::capture() {
    uint64_t firstCaptureUs = 0;
    bool firstBlock = true;
    const auto enforceDuration = [&]() {
        if (firstCaptureUs && durationReached(firstCaptureUs, esp_timer_get_time(), captureInfo.limit))
            stop(StopReason::Limit);
    };
    while (request != Request::Stop && !producerFailed) {
        enforceDuration();
        if (request == Request::Stop) break;
        if (request == Request::Pause) {
            status = RecordState::Paused;
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        if (!acquireMic(MicOwner::Recorder, sampleRateHz)) {
            producerFailed = true;
            break;
        }

        uint8_t pending[2] = {};
        size_t count = 0;
        bool started = false;
        uint32_t completedAt = millis();
        while (count || (request == Request::Run && !producerFailed)) {
            enforceDuration();
            if (!started && count == 1 && M5Cardputer.Mic.isRecording()) {
                started = true;
                if (!firstCaptureUs) {
                    firstCaptureUs = esp_timer_get_time();
                    const auto firstMs = millis();
                    portENTER_CRITICAL(&viewLock);
                    captureStartedUs = firstCaptureUs;
                    display.startedMs = firstMs;
                    display.started = true;
                    portEXIT_CRITICAL(&viewLock);
                }
                if (request == Request::Run) status = RecordState::Recording;
            }
            if (started && count) {
                // isRecording gives the number of SDK slots still owned by the mic task.
                const size_t active = M5Cardputer.Mic.isRecording();
                if (active == 0 && request == Request::Run) ++dropped;
                if (count > active) {
                    completedAt = millis();
                    if (firstBlock) {
                        portENTER_CRITICAL(&viewLock);
                        display.firstBlockMs = completedAt;
                        display.hasFirstBlock = true;
                        portEXIT_CRITICAL(&viewLock);
                        firstBlock = false;
                    }
                }
                while (count > active) {
                    xQueueSend(ready, &pending[0], 0);
                    pending[0] = pending[1];
                    --count;
                }
            }

            while (count < 2 && request == Request::Run && !producerFailed) {
                // Wait for SDK ownership of the first slot. A second record()
                // could otherwise block inside the SDK if its task failed to start.
                if (!started && count == 1) break;
                uint8_t index;
                if (xQueueReceive(available, &index, 0) != pdPASS) {
                    if (count == 0) {
                        ++dropped;
                        failure = RecordIssue::AudioGap;
                        producerFailed = true;
                    }
                    break;
                }
                if (!queueMic(MicOwner::Recorder, block[index], Samples)) {
                    xQueueSend(available, &index, 0);
                    producerFailed = true;
                    break;
                }
                pending[count++] = index;
            }

            if (count && millis() - completedAt > 1000) {
                ++dropped;
                failure = RecordIssue::AudioGap;
                producerFailed = true;
                break;
            }
            vTaskDelay(1);
        }
        releaseMic(MicOwner::Recorder);
    }
}

}
