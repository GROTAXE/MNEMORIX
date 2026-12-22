#include "App.h"

namespace {
mnx::App& app() {
    static mnx::App instance;
    return instance;
}
}

void setup() { app().begin(); }
void loop() { app().tick(); }
