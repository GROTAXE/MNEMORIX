#pragma once
#include <stdint.h>
namespace mnx { namespace usbAudio {
#if defined(MNX_HOST) && !defined(MNX_MEDIA_TEST)
inline bool selected() { return false; }
inline bool supported() { return false; }
inline void boot() {}
inline bool computerAttached() { return false; }
inline void switchRole() {}
inline bool poll() { return false; }
inline const char* diagnostics() { return "USB OFF"; }
inline const char* status() { return "USB OFF"; }
inline bool start(bool = false) { return false; }
inline void stop() {}
inline bool active() { return false; }
inline unsigned outstanding() { return 0; }
inline bool drained() { return true; }
inline bool queue(const int16_t*, unsigned, unsigned, unsigned) { return false; }
inline unsigned volume() { return 10; }
inline void adjust(int) {}
inline void mute(bool) {}
#else
bool selected();
bool supported();
void boot();
bool computerAttached();
void switchRole();
bool poll();
const char* diagnostics();
const char* status();
bool start(bool tone = false);
void stop();
bool active();
unsigned outstanding();
bool drained();
// Storage remains owned by Player until the corresponding buffer is consumed.
bool queue(const int16_t* samples, unsigned frames, unsigned rate, unsigned channels);
unsigned volume();
void adjust(int direction);
void mute(bool);
#endif
} }
