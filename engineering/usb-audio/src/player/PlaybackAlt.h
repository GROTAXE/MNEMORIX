#pragma once
#include <stdint.h>
#include <stdbool.h>

// This application sends one 192-byte packet per millisecond, with no feedback pipe.
static inline bool headphone_alt_matches(unsigned tag, unsigned channels, unsigned bits,
        unsigned slot_bytes, unsigned attributes, unsigned endpoint, unsigned interval,
        unsigned mps, bool single_data_ep, unsigned freq_count, const uint32_t *frequencies) {
    if (tag != 1 || channels != 2 || bits != 16 || slot_bytes != 2 ||
        attributes != 9 || !single_data_ep || endpoint == 0 || endpoint > 15 ||
        interval != 1 || mps < 192 || mps > 600) return false;
    if (!freq_count) return frequencies[0] <= 48000 && frequencies[1] >= 48000;
    for (unsigned i = 0; i < freq_count; ++i) if (frequencies[i] == 48000) return true;
    return false;
}
