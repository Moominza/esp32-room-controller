#pragma once

// GPIO checks for a classic ESP32 module (ESP32-WROOM-32).

#include <stddef.h>

namespace room
{
enum class PinDirection
{
  Input,
  Output
};

struct PinAssignment
{
  const char* name;
  int pin;  // -1 = not connected
  PinDirection direction;
  bool optional;
};

enum class PinIssue
{
  None,
  Missing,        // required pin set to -1
  DoesNotExist,   // not a usable GPIO number
  FlashPin,       // GPIO6..11, wired to the SPI flash
  ConsolePin,     // GPIO1/3, used by the USB serial console
  InputOnly,      // GPIO34..39 configured as output
  Duplicate,      // used twice
  StrappingPin    // warning only: affects boot mode
};

PinIssue checkPin(const PinAssignment* assignments, size_t count, size_t index);
bool pinIssueIsError(PinIssue issue);
const char* pinIssueText(PinIssue issue);
}  // namespace room
