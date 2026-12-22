#include "MetroOutput.h"
#include "Hal.h"
#ifndef MNX_HOST
#include <esp_timer.h>
#endif
namespace mnx { namespace metro {
namespace {
Settings config;
Event view;
Engine clockwork;
unsigned previewBeats;
bool finished(const Event& e, const Settings& c) {
    return previewBeats && ((e.bar - 1) * c.length() + e.beat >= previewBeats);
}
#ifndef MNX_HOST
portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
TaskHandle_t worker;
SemaphoreHandle_t stopped;
bool closing, changed;
constexpr int Channel=2;
void run(void*) {
    bool ownsSpeaker=false;
    uint8_t priorVolume=0;
    portENTER_CRITICAL(&guard);
    Settings c=config;
    portEXIT_CRITICAL(&guard);
    bool started=false;
    for (;;) {
        portENTER_CRITICAL(&guard);
        bool quit=closing, edit=changed;
        if (edit) { c=config; changed=false; }
        portEXIT_CRITICAL(&guard);
        if (quit) break;
        uint64_t now=nowUs();
        if (edit && started) { clockwork.configure(now,c); clockwork.refresh(now); }
        if (c.v[SoundOn] && !ownsSpeaker) {
            ownsSpeaker=M5Cardputer.Speaker.begin();
            if (ownsSpeaker) priorVolume=M5Cardputer.Speaker.getVolume();
        } else if (!c.v[SoundOn] && ownsSpeaker) {
            M5Cardputer.Speaker.stop(Channel);
            M5Cardputer.Speaker.end();
            M5Cardputer.Speaker.setVolume(priorVolume);
            ownsSpeaker=false;
        }
        now=nowUs();
        if (!started) { clockwork.start(now,c); started=true; }
        Event e;
        if (clockwork.poll(now,c,e)) {
            if (finished(e,c)) {
                e.bar=UINT32_MAX;
                portENTER_CRITICAL(&guard);
                view=e;
                portEXIT_CRITICAL(&guard);
                ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
                continue;
            }
            if (ownsSpeaker && e.kind!=Rest && c.v[Volume]) {
                auto tone=click(c,e.kind);
                auto& speaker=M5Cardputer.Speaker;
                speaker.setVolume(c.v[Volume]*(e.kind==Sub ? 1 : 2)*255/200);
                // One short unsigned PCM cycle per voice. tone() repeats from flash.
                static constexpr uint8_t waves[][8]={
                    {128,210,244,210,128,46,12,46}, {128,246,170,132,88,102,72,86},
                    {235,235,235,128,21,21,21,128}, {242,116,188,57,132,93,105,91},
                    {230,230,230,230,25,25,25,25}, {128,162,183,162,128,94,73,94}
                };
                speaker.tone(tone.hz,tone.ms,Channel,true,waves[c.v[Voice]],8);
            }
            portENTER_CRITICAL(&guard);
            view=e;
            portEXIT_CRITICAL(&guard);
        }
        now=nowUs();
        auto due=clockwork.deadline();
        ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(due>now ? (due-now+999)/1000 : 0));
    }
    if (ownsSpeaker) {
        M5Cardputer.Speaker.stop(Channel); M5Cardputer.Speaker.end();
        M5Cardputer.Speaker.setVolume(priorVolume);
    }
    xSemaphoreGive(stopped);
    vTaskDelete(nullptr);
}
#endif
}
uint64_t nowUs() {
#ifdef MNX_HOST
    return uint64_t(millis())*1000;
#else
    return esp_timer_get_time();
#endif
}
bool launch(const Settings& c, unsigned limit) {
    previewBeats=limit;
    config=c; view={};
#ifdef MNX_HOST
    clockwork.start(nowUs(),c);
#else
    closing=false; changed=false;
    stopped=xSemaphoreCreateBinary();
    if (!stopped) return false;
    if (xTaskCreatePinnedToCore(run,"mnx-beat",3584,nullptr,4,&worker,1)!=pdPASS) {
        vSemaphoreDelete(stopped); stopped=nullptr; worker=nullptr; return false;
    }
#endif
    return true;
}
void update(const Settings& c) {
#ifdef MNX_HOST
    config=c; clockwork.configure(nowUs(),c); clockwork.refresh(nowUs());
#else
    portENTER_CRITICAL(&guard);
    config=c; changed=true;
    portEXIT_CRITICAL(&guard);
    xTaskNotifyGive(worker);
#endif
}
void halt() {
#ifndef MNX_HOST
    portENTER_CRITICAL(&guard);
    closing=true;
    portEXIT_CRITICAL(&guard);
    xTaskNotifyGive(worker);
    xSemaphoreTake(stopped,portMAX_DELAY);
    vSemaphoreDelete(stopped); worker=nullptr;
#endif
    view={};
}
Event latest() {
#ifdef MNX_HOST
    Event e;
    if (clockwork.poll(nowUs(),config,e)) {
        if (finished(e,config)) e.bar=UINT32_MAX;
        view=e;
    }
    return view;
#else
    portENTER_CRITICAL(&guard);
    Event result=view;
    portEXIT_CRITICAL(&guard);
    return result;
#endif
}
} }
