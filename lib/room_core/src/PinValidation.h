#pragma once

// GPIO checks for ESP32-WROOM-32 and ESP32-S3 modules.

#include <stddef.h>

namespace room
{
enum class Chip
{
  Esp32,
  Esp32S3
};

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
  FlashPin,       // wired to the SPI flash (ESP32 6..11, S3 26..32)
  ConsolePin,     // used by the serial console (ESP32 1/3, S3 43/44)
  InputOnly,      // ESP32 GPIO34..39 configured as output
  UsbPin,         // warning only: S3 GPIO19/20, the native USB port
  PsramPin,       // warning only: S3 GPIO33..37, used by octal PSRAM modules
  Duplicate,      // used twice
  StrappingPin    // warning only: affects boot mode
};

PinIssue checkPin(const PinAssignment* assignments, size_t count, size_t index,
                  Chip chip = Chip::Esp32);
bool pinIssueIsError(PinIssue issue);
const char* pinIssueText(PinIssue issue);
}  // namespace room
