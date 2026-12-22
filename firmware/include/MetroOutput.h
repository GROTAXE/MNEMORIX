#pragma once
#include "Metronome.h"

namespace mnx { namespace metro {
// One audio worker per foreground session. The UI consumes the latest event.
bool launch(const Settings&, unsigned previewBeats = 0);
void update(const Settings&);
void halt();
Event latest();
uint64_t nowUs();
} }
