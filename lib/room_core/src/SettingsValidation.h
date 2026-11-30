#pragma once

#include <stddef.h>
#include <stdint.h>

namespace room
{
// Device, room, sensor and zone names: 1..maxBytes, no control characters,
// not only spaces. UTF-8 is accepted.
bool validName(const char* text, size_t maxBytes = 32);
bool validSsid(const char* text);  // 1..32 bytes
// Empty (open network), 8..63 characters, or a 64 digit hex key.
bool validWifiPassword(const char* text);
// "AA:BB:CC:DD:EE:FF" (either case).
bool parseBssid(const char* text, uint8_t out[6]);
}  // namespace room
