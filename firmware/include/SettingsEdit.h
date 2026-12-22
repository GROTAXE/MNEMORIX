#pragma once

#include "FeedbackSettings.h"

namespace mnx {

class BrightnessEdit {
public:
    void begin(uint8_t current) { draft = current; }
    void adjust(int direction) {
        const int next = int(draft) + (direction > 0 ? 16 : direction < 0 ? -16 : 0);
        draft = next < MinLcdBrightness ? MinLcdBrightness : next > 255 ? 255 : next;
    }
    uint8_t value() const { return draft; }

private:
    uint8_t draft = MinLcdBrightness;
};

}
