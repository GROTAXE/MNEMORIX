#include "Mmx.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace mnx {
namespace {
bool number(const char*& p, uint32_t& out) {
    if (*p < '0' || *p > '9') return false;
    out = 0;
    do {
        const unsigned digit = *p++ - '0';
        if (out > (UINT32_MAX - digit) / 10u) return false;
        out = out * 10u + digit;
    } while (*p >= '0' && *p <= '9');
    return true;
}
}

bool mmxRange(const char* header, uint32_t size, MmxRange& out) {
    if (!size) return false;
    out.first = 0;
    out.last = size - 1;
    if (!header) return true;
    if (strncmp(header, "bytes=", 6)) return false;
    const char* p = header + 6;
    if (*p == '-') {
        uint32_t suffix;
        ++p;
        if (!number(p, suffix) || *p || !suffix) return false;
        out.first = size - std::min(size, suffix);
        return true;
    }
    if (!number(p, out.first) || *p++ != '-' || out.first >= size) return false;
    if (!*p) return true;
    uint32_t requested;
    if (!number(p, requested) || *p || requested < out.first) return false;
    out.last = std::min(out.last, requested);
    return true;
}

bool mmxLocalAddress(const char* text, uint32_t& address) {
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t octet;
        if (!number(text, octet) || octet > 255 || (i < 3 && *text++ != '.')) return false;
        value = (value << 8) | octet;
    }
    if (*text || (value & 255) != 1) return false;
    if ((value >> 24) != 10 && (value >> 20) != 0xac1 && (value >> 16) != 0xc0a8) return false;
    address = value;
    return true;
}

void mmxIpText(uint32_t ip, char* out, size_t capacity) {
    snprintf(out, capacity, "%u.%u.%u.%u", unsigned(ip >> 24), unsigned(ip >> 16 & 255),
        unsigned(ip >> 8 & 255), unsigned(ip & 255));
}

bool mmxSsid(const char* name) {
    const auto length = strlen(name);
    if (!length || length > 32) return false;
    for (const char* p = name; *p; ++p) if (*p < 32 || *p > 126) return false;
    return true;
}

bool mmxPassword(const char* value) {
    const auto length = strlen(value);
    if (length < 12 || length > 63) return false;
    for (const char* p = value; *p; ++p) if (*p < 33 || *p > 126) return false;
    return true;
}

size_t mmxDns(uint8_t* packet, size_t size, size_t capacity, uint32_t ip) {
    if (size < 17 || size > capacity || packet[2] & 0xf8 || packet[4] || packet[5] != 1) return 0;
    size_t cursor = 12;
    while (cursor < size && packet[cursor]) {
        const unsigned label = packet[cursor++];
        if (label > 63 || label > size - cursor || cursor + label > 267) return 0;
        cursor += label;
    }
    if (cursor >= size || size - cursor < 5) return 0;
    ++cursor;
    const bool answer = !packet[cursor] && packet[cursor + 1] == 1
        && !packet[cursor + 2] && packet[cursor + 3] == 1;
    cursor += 4;
    packet[2] = 0x84;
    packet[3] = 0;
    packet[6] = packet[8] = packet[9] = packet[10] = packet[11] = 0;
    packet[7] = answer;
    if (!answer) return cursor;
    if (capacity - cursor < 16) return 0;
    const uint8_t record[] = {0xc0, 0x0c, 0, 1, 0, 1, 0, 0, 0, 5, 0, 4,
        uint8_t(ip >> 24), uint8_t(ip >> 16), uint8_t(ip >> 8), uint8_t(ip)};
    memcpy(packet + cursor, record, sizeof(record));
    return cursor + sizeof(record);
}
}
