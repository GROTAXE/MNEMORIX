#include "UsbAudio.h"
#include <M5Cardputer.h>
#include <USB.h>
#include <atomic>
#include <algorithm>
#include <esp_system.h>
#include "usb/usb_host.h"
#include "usb/uac_host.h"

namespace {
RTC_NOINIT_ATTR uint32_t nextRole;
constexpr uint32_t HostOnce = 0x4d4e5824;
bool hostSession;
}

// Arduino claims the shared PHY before setup(). A one-shot software restart
// allows the same image to use either role and preserves normal CDC on boot.
extern "C" bool __real__ZN6ESPUSB5beginEv(ESPUSB*);
extern "C" bool __wrap__ZN6ESPUSB5beginEv(ESPUSB* self) {
    static bool checkedRole;
    if (!checkedRole) {
        hostSession = nextRole == HostOnce && esp_reset_reason() == ESP_RST_SW;
        nextRole = 0;
        checkedRole = true;
    }
    return !hostSession && __real__ZN6ESPUSB5beginEv(self);
}

namespace mnx { namespace usbAudio {
namespace {
constexpr unsigned Frames = 144;
struct Chunk { const int16_t* pcm; unsigned frames, rate, channels; };
Chunk chunks[2];
SemaphoreHandle_t lock;
TaskHandle_t worker;
unsigned head, count, inputAt, phase, filled, toneAt;
int16_t block[Frames*2], prev[2], sample[2];
bool primed, streaming, testing, broken;
std::atomic<bool> gone{false}, transferError{false}, muted{false};
std::atomic<unsigned> address{0}, gain{10}, gaps{0}, errors{0};
uint32_t lastInput, lastWrite;
uac_host_device_handle_t dac;
char label[36] = "Speaker";
void describe(const char *text) { snprintf(label,sizeof(label),"%s",text); }
void fail(const char *op, esp_err_t err) { snprintf(label,sizeof(label),"%s: %s",op,esp_err_to_name(err)); }
void attached(uint8_t addr,uint8_t iface,uac_host_driver_event_t evt,void*) {
    if (evt == UAC_HOST_DRIVER_EVENT_TX_CONNECTED) address.store((unsigned(addr)<<8)|iface);
}
void event(uac_host_device_handle_t,uac_host_device_event_t evt,void*) {
    if (evt == UAC_HOST_DRIVER_EVENT_DISCONNECTED) gone = true;
    if (evt == UAC_HOST_DEVICE_EVENT_TRANSFER_ERROR) { ++errors; transferError = true; }
    if (evt == UAC_HOST_DEVICE_EVENT_TX_EMPTY) ++gaps;
}
void hostEvents(void*) {
    for (;;) { uint32_t flags; usb_host_lib_handle_events(portMAX_DELAY,&flags); }
}
void fill() {
    const int level = muted.load() ? 0 : gain.load();
    if (testing) {
        while (filled < Frames && toneAt < 48000) {
            unsigned half = toneAt % 24000;
            unsigned fade = std::min(240u,std::min(half,23999-half));
            int16_t v = sinf((toneAt%1200)*(2*PI*440/48000))*3000*(level/100.f)*(fade/240.f);
            block[filled*2] = toneAt < 24000 ? v : 0;
            block[filled*2+1] = toneAt < 24000 ? 0 : v;
            ++filled; ++toneAt;
        }
    }
    while (count && filled < Frames) {
        auto &c = chunks[head];
        if (phase < c.rate) {
            if (inputAt == c.frames) {
                head ^= 1; --count; inputAt = 0; continue;
            }
            prev[0] = sample[0]; prev[1] = sample[1];
            sample[0] = c.pcm[inputAt*c.channels];
            sample[1] = c.pcm[inputAt*c.channels+c.channels-1];
            if (!primed) { prev[0]=sample[0]; prev[1]=sample[1]; primed=true; }
            ++inputAt; phase += 48000;
        }
        phase -= c.rate;
        for (int ch=0; ch<2; ++ch) {
            const int32_t delta = int32_t(prev[ch])-sample[ch];
            block[2*filled+ch] = (sample[ch] + int64_t(delta)*phase/48000)*level/100;
        }
        ++filled;
    }
}
void transport(void*) {
    for (;;) {
        bool progressed = false;
        xSemaphoreTake(lock,portMAX_DELAY);
        if (streaming && !gone && !transferError) {
            fill();
            if (filled && filled < Frames && millis()-lastInput >= 12) {
                memset(block+2*filled,0,(Frames-filled)*4); filled=Frames;
            }
            if (filled == Frames) {
                auto err = uac_host_device_write(dac,(uint8_t*)block,sizeof(block),0);
                if (err == ESP_OK) { filled=0; lastWrite=millis(); progressed=true; }
                else if (err != ESP_FAIL || millis()-lastWrite>1000) { ++errors; transferError=true; }
            }
        }
        xSemaphoreGive(lock);
        if (!progressed) vTaskDelay(1);
    }
}
}
bool selected() { return hostSession; }
bool supported() { return M5.getBoard() == m5::board_t::board_M5Cardputer; }
bool computerAttached() { return !hostSession && bool(USB); }
void switchRole() { nextRole = selected() ? 0 : HostOnce; ESP.restart(); }
const char* status() { return label; }

const char* diagnostics() {
    static char line[48];
    static unsigned page;
    switch (page++ % 3) {
        case 0: snprintf(line,sizeof(line),"Heap %u min %u",ESP.getFreeHeap(),ESP.getMinFreeHeap()); break;
        case 1: snprintf(line,sizeof(line),"Block %u stack %u",ESP.getMaxAllocHeap(),
                         worker ? unsigned(uxTaskGetStackHighWaterMark(worker)) : 0); break;
        default: snprintf(line,sizeof(line),"USB errors %u / gaps %u",errors.load(),gaps.load()); break;
    }
    return line;
}
unsigned volume() { return gain.load(); }
void adjust(int direction) { gain = constrain(int(gain.load())+direction*5,0,60); }
void mute(bool value) { muted=value; }

void boot() {
    if (!selected()) return;
    if (!supported()) { describe("Unsupported board"); return; }
    lock=xSemaphoreCreateMutex();
    if (!lock) { describe("USB low memory"); return; }
    usb_host_config_t cfg{}; cfg.intr_flags=ESP_INTR_FLAG_LEVEL1;
    auto err=usb_host_install(&cfg);
    if (err!=ESP_OK) { fail("Host",err); return; }
    uac_host_driver_config_t d{};
    d.create_background_task=true; d.task_priority=6; d.stack_size=5120; d.core_id=0; d.callback=attached;
    err=uac_host_install(&d);
    if (err!=ESP_OK) { fail("UAC",err); return; }
    if (xTaskCreatePinnedToCore(hostEvents,"usb-events",4096,nullptr,5,nullptr,0)!=pdPASS ||
        xTaskCreatePinnedToCore(transport,"usb-pcm",3584,nullptr,4,&worker,0)!=pdPASS) {
        broken=true; describe("USB task memory / reboot"); return;
    }
    describe("Waiting for DAC");
}
void stop() {
    if (!lock) return;
    xSemaphoreTake(lock,portMAX_DELAY);
    const bool running=streaming;
    streaming=testing=false; head=count=inputAt=phase=filled=0; primed=false;
    xSemaphoreGive(lock);
    if (running && !gone) {
        auto err=uac_host_device_stop(dac);
        for (int i=0;err==ESP_ERR_INVALID_STATE && !gone && i<50;++i) {
            delay(4); err=uac_host_device_stop(dac);
        }
        if (err!=ESP_OK && !gone) { broken=true; fail("USB stop",err); }
    }
}
bool poll() {
    if (!hostSession || broken || !lock) return false;
    bool changed=false;
    if (gone.load() && dac) {
        stop();
        auto err=uac_host_device_close(dac);
        for (int i=0; err==ESP_ERR_INVALID_STATE && i<100; ++i) { delay(5); err=uac_host_device_close(dac); }
        if (err!=ESP_OK) { broken=true; fail("USB release",err); return true; }
        dac=nullptr; gone=false; transferError=false; describe("DAC disconnected"); changed=true;
    }
    unsigned dev=address.exchange(0);
    if (dev && !dac) {
        uac_host_device_config_t c{}; c.addr=dev>>8; c.iface_num=dev&255;
        c.buffer_size=16*sizeof(block); c.buffer_threshold=6*sizeof(block); c.callback=event;
        auto err=uac_host_device_open(&c,&dac);
        if (err==ESP_OK) {
            uac_host_dev_info_t info{}; uac_host_get_device_info(dac,&info);
            snprintf(label,sizeof(label),"DAC %04X:%04X",info.VID,info.PID);
        } else fail("DAC open",err);
        changed=true;
    }
    if (transferError.exchange(false)) { stop(); describe("USB transfer failed"); changed=true; }
    if (testing && drained()) { stop(); changed=true; }
    return changed;
}
bool active() { return streaming && !gone && !transferError && !broken; }
bool start(bool tone) {
    if (!dac || gone || broken) return false;
    if (streaming) stop();
    if (broken || gone) return false;
    uac_host_stream_config_t f{}; f.channels=2; f.bit_resolution=16; f.sample_freq=48000;
    auto err=uac_host_device_start(dac,&f);
    if (err!=ESP_OK) { fail("48k stereo",err); return false; }
    int16_t hw;
    if (uac_host_device_get_volume_db(dac,&hw)==ESP_OK && hw < -48*256)
        uac_host_device_set_volume_db(dac,-18*256);
    uac_host_device_set_mute(dac,false);
    xSemaphoreTake(lock,portMAX_DELAY);
    lastInput=lastWrite=millis(); gaps=0; toneAt=0; testing=tone; streaming=true;
    xSemaphoreGive(lock);
    return true;
}
bool queue(const int16_t* pcm,unsigned frames,unsigned rate,unsigned channels) {
    if (!active() || rate<8000 || rate>48000 || !frames || (channels!=1 && channels!=2)) return false;
    xSemaphoreTake(lock,portMAX_DELAY);
    bool ok=count<2;
    if (ok) { chunks[(head+count)%2]={pcm,frames,rate,channels}; ++count; lastInput=millis(); }
    xSemaphoreGive(lock);
    return ok;
}
unsigned outstanding() {
    if (!lock) return 0;
    xSemaphoreTake(lock,portMAX_DELAY);
    unsigned n=count;
    xSemaphoreGive(lock); return n;
}
bool drained() {
    if (!lock) return true;
    xSemaphoreTake(lock,portMAX_DELAY);
    bool done=!count && !filled && (!testing || toneAt==48000) && millis()-lastWrite>65;
    xSemaphoreGive(lock); return done;
}
} }
