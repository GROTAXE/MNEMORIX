#include "PhoneTime.h"
#include <cstring>
#include <climits>

namespace mnx { namespace phone {
bool Peer::valid() const {
    const uint8_t empty[6] = {};
    return type <= 1 && memcmp(id,empty,6) != 0;
}
bool Peer::matches(const Peer& p) const {
    return valid() && type == p.type && !memcmp(id,p.id,6);
}
bool Preferences::valid() const {
    return version == Preferences{}.version && timeout < 4 && retry < 6 && source <= Source::Estimate
        && automatic <= 1 && restart <= 1 && fixedZone <= 1 && ntp <= 1 && trusted + removing <= 1
        && (!(trusted || removing) || peer.valid()) && offset >= -840 && offset <= 840
        && (!last || (last >= FirstEpoch-50400 && last < EndEpoch+50400))
        && (!lastPhone || (lastPhone >= FirstEpoch-50400 && lastPhone < EndEpoch+50400));
}
unsigned Preferences::seconds() const {
    constexpr uint8_t values[] = {5,10,15,30};
    return values[timeout < 4 ? timeout : 1];
}
void Preferences::revoke() {
    trusted = automatic = restart = 0;
    lastPhone = 0;
    removing = 1; // Persist the tombstone before asking the stack to remove the bond.
}

Result Cts::parse(const Preferences& p, Sample& out, int64_t referenceUtc) const {
    DateTime d;
    d.year = current[0] | current[1] << 8;
    d.month = current[2]; d.day = current[3];
    d.hour = current[4]; d.minute = current[5]; d.second = current[6];
    if (current[9] & 0xf0 || (current[7] && current[7] != (weekday(d)+6)%7+1)) return Result::Invalid;
    if (hasReference && (reference[0] > 6 || (reference[3] > 23 && reference[3] != 255))) return Result::Invalid;
    const int zone = int8_t(local[0]);
    const unsigned dst = local[1];
    if (hasLocal && ((zone != -128 && (zone < -48 || zone > 56)) ||
        (dst != 0 && dst != 2 && dst != 4 && dst != 8 && dst != 255))) return Result::Invalid;
    if (p.fixedZone) d.offset = p.offset;
    else if (!hasLocal || zone == -128 || dst == 255) return Result::Zone;
    else d.offset = (zone + int(dst)) * 15;
    int64_t utc;
    // Arduino-ESP32 2.x uses signed 32-bit time_t. Never wrap the system clock.
    if (!toUtc(d,utc) || utc > INT32_MAX) return Result::Invalid;
    if (referenceUtc && (utc < referenceUtc-300 || utc > referenceUtc+300)) return Result::Jump;
    out.utc = utc;
    out.offset = d.offset;
    return Result::Ok;
}
void Retry::boot(const Preferences& p, bool reboot, bool kept, uint32_t now) {
    retried = false;
    scheduled = p.trusted && p.automatic && p.retry != 5 && (reboot ? p.restart : !kept);
    start = now;
    delay = 0;
}
void Retry::failed(const Preferences& p, uint32_t now) {
    scheduled = p.trusted && p.automatic && p.retry && p.retry < 5 && (p.retry != 1 || !retried);
    retried = true;
    start = now;
    delay = p.retry == 1 ? 30000 : (p.retry == 2 ? 5 : p.retry == 3 ? 15 : 30) * 60000u;
}
const char* status(Result r) {
    static const char* const names[] = {"--","SYNCED","REMOVED","CANCELLED","PHONE TIMEOUT","LINK LOST","AUTH FAILED",
        "CTS UNAVAILABLE","INVALID TIME","SET UTC OFFSET","BUSY","LOW MEMORY","NVS ERROR","BLE ERROR","STOP FAILED","CHECK CLOCK"};
    return names[unsigned(r)];
}
const char* phase(Stage s) {
    static const char* const names[] = {"OFF","STARTING","WAITING FOR PHONE","AUTHENTICATING","COMPARE CODE",
        "BONDING","CHECKING CTS","READING TIME","CLOSING","CHECK RADIO"};
    return names[unsigned(s)];
}
const char* sourceName(Source s) {
    static const char* const names[] = {"UNKNOWN","MANUAL","BLE CTS","NTP","INTERNAL","ESTIMATE"};
    return names[unsigned(s)];
}
}}
