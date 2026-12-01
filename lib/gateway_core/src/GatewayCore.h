#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace gateway
{
inline bool expired(uint32_t now, uint32_t since, uint32_t duration)
{
  return uint32_t(now - since) >= duration;
}

// Never execute a truncated command, even if its prefix is valid.
class Line
{
public:
  enum Result { Pending, Complete, TooLong };
  Result feed(char c)
  {
    if (c == '\r') return Pending;
    if (c == '\n') {
      text_[length_] = 0;
      return overflow_ ? TooLong : Complete;
    }
    if (length_ < sizeof(text_) - 1) text_[length_++] = c;
    else overflow_ = true;
    // Embedded NUL/control bytes must not turn a longer command into STATUS.
    if (uint8_t(c) < 32 || uint8_t(c) > 126) overflow_ = true;
    return Pending;
  }
  const char* text() const { return text_; }
  void reset() { length_ = 0; overflow_ = false; text_[0] = 0; }
private:
  char text_[96] = {};
  uint8_t length_ = 0;
  bool overflow_ = false;
};

inline bool validKey(const char* key, size_t minimumLength = 16)
{
  size_t n = strlen(key);
  if (minimumLength < 4 || minimumLength > 32 || n < minimumLength || n > 32) return false;
  for (size_t i = 0; i < n; ++i)
    if (key[i] < 33 || key[i] > 126) return false;
  return true;
}

inline const char* authenticate(const char* line, const char* key, size_t minimumLength = 16)
{
  const char* space = strchr(line, ' ');
  if (!validKey(key, minimumLength) || !space) return nullptr;
  size_t n = size_t(space - line), k = strlen(key);
  uint8_t difference = uint8_t(n ^ k);
  // Key comparison does not early-exit on a mismatched character.
  for (size_t i = 0; i < k; ++i)
    difference |= uint8_t(key[i]) ^ uint8_t(i < n ? line[i] : 0);
  return difference == 0 ? space + 1 : nullptr;
}

inline uint16_t crc16(const uint8_t* data, size_t size)
{
  uint16_t crc = 0xFFFF;
  while (size--) {
    crc ^= *data++;
    for (uint8_t bit = 0; bit < 8; ++bit)
      crc = (crc & 1) ? uint16_t((crc >> 1) ^ 0xA001) : uint16_t(crc >> 1);
  }
  return crc;
}
} // namespace gateway
