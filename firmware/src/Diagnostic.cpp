#include "Hal.h"
#include <SD.h>
#include <esp_ota_ops.h>

namespace {
int16_t samples[1600];
bool capturing = false;
bool hadKey = false;
bool microphoneActive = false;
uint32_t captureStarted = 0;

void result(const char* label, int value) {
    auto& lcd = M5Cardputer.Display;
    lcd.fillRect(4, 97, 232, 15, TFT_BLACK);
    lcd.setCursor(4, 99);
    lcd.printf("%s %d", label, value);
    Serial.printf("%s %d\n", label, value);
}
}

void setup() {
    Serial.begin(115200);
    const bool screen = mnx::beginHardware();
    const bool sd = mnx::mountCard();
    const auto* part = esp_ota_get_running_partition();
    auto& lcd = M5Cardputer.Display;
    lcd.fillScreen(TFT_BLACK);
    lcd.setTextColor(TFT_CYAN);
    lcd.setCursor(4, 4);
    lcd.printf("MNEMORIX / DIAGNOSTIC\n\n");
    lcd.setTextColor(TFT_WHITE);
    lcd.printf("%s / chip rev %u\n", mnx::boardName(), ESP.getChipRevision());
    lcd.printf("LCD %dx%d  SD %s\n", lcd.width(), lcd.height(), sd ? "OK" : "--");
    lcd.printf("Slot %s: %lu B\n", part ? part->label : "--", part ? (unsigned long)part->size : 0);
    lcd.printf("Battery %d%%  Free heap %luK\n", mnx::batteryPercent(), (unsigned long)(ESP.getFreeHeap() / 1024));
    lcd.drawString("M mic   T speaker   keys below", 4, 120);
    Serial.printf("DISPLAY=%d SD=%d SLOT=%s SIZE=%lu\n", screen, sd, part ? part->label : "--", part ? (unsigned long)part->size : 0);
}

void loop() {
    M5Cardputer.update();
    auto& mic = M5Cardputer.Mic;
    auto& speaker = M5Cardputer.Speaker;
    if (capturing) {
        const auto active = mic.isRecording();
        microphoneActive = microphoneActive || active;
        const bool finished = microphoneActive && !active;
        if (finished || millis() - captureStarted > 750) {
            mic.end();
            capturing = false;
            int peak = 0;
            if (finished) for (const int16_t sample : samples) peak = max(peak, abs(int(sample)));
            result(finished ? "Mic peak" : "Mic timeout", peak);
        }
    }
    const bool down = M5Cardputer.Keyboard.isPressed();
    if (!capturing && down && !hadKey) {
        const auto& keys = M5Cardputer.Keyboard.keysState();
        const char key = keys.word.empty() ? 0 : keys.word.front();
        if (key == 'm') {
            speaker.end();
            microphoneActive = false;
            captureStarted = millis();
            capturing = mic.begin() && mic.record(samples, 1600, 16000);
            if (!capturing) { mic.end(); result("Mic start", 0); }
            else result("Sampling", 1);
        } else if (key == 't') {
            mic.end();
            speaker.setVolume(55);
            result("Speaker tone", speaker.begin() && speaker.tone(740, 180));
        } else {
            result("Key code", key ? key : keys.enter ? 13 : keys.del ? 8 : 0);
        }
    }
    hadKey = down;
    delay(3);
}
