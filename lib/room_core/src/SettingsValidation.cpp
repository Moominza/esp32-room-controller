#include "SettingsValidation.h"

#include <ctype.h>
#include <string.h>

namespace room
{
bool validName(const char* text, size_t maxBytes)
{
  if (text == nullptr) return false;
  const size_t length = strlen(text);
  if (length == 0 || length > maxBytes) return false;
  bool visible = false;
  for (size_t i = 0; i < length; i++)
  {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c < 0x20 || c == 0x7F) return false;
    visible |= c != ' ';
  }
  return visible;
}

bool validSsid(const char* text)
{
  if (text == nullptr) return false;
  const size_t length = strlen(text);
  return length >= 1 && length <= 32;
}

bool validWifiPassword(const char* text)
{
  if (text == nullptr) return false;
  const size_t length = strlen(text);
  if (length == 0) return true;
  if (length == 64)
  {
    for (size_t i = 0; i < length; i++)
    {
      if (!isxdigit(static_cast<unsigned char>(text[i]))) return false;
    }
    return true;
  }
  return length >= 8 && length <= 63;
}

bool parseBssid(const char* text, uint8_t out[6])
{
  if (text == nullptr || strlen(text) != 17) return false;
  uint8_t value[6] = {};
  for (int i = 0; i < 17; i++)
  {
    const char c = text[i];
    if (i % 3 == 2)
    {
      if (c != ':') return false;
      continue;
    }
    if (!isxdigit(static_cast<unsigned char>(c))) return false;
    const int digit = c <= '9' ? c - '0' : (toupper(static_cast<unsigned char>(c)) - 'A' + 10);
    value[i / 3] = static_cast<uint8_t>((value[i / 3] << 4) | digit);
  }
  memcpy(out, value, 6);
  return true;
}
}  // namespace room
