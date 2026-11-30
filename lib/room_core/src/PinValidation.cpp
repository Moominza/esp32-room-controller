#include "PinValidation.h"

namespace room
{
namespace
{
bool exists(Chip chip, int pin)
{
  if (chip == Chip::Esp32S3) return pin >= 0 && pin <= 48 && !(pin >= 22 && pin <= 25);
  return pin >= 0 && pin <= 39 && pin != 20 && pin != 24 && !(pin >= 28 && pin <= 31);
}
}  // namespace

PinIssue checkPin(const PinAssignment* assignments, size_t count, size_t index, Chip chip)
{
  if (assignments == nullptr || index >= count)
  {
    return PinIssue::DoesNotExist;
  }
  const PinAssignment& a = assignments[index];
  const int pin = a.pin;

  if (pin == -1)
  {
    return a.optional ? PinIssue::None : PinIssue::Missing;
  }
  const bool s3 = chip == Chip::Esp32S3;
  if (!exists(chip, pin))
  {
    return PinIssue::DoesNotExist;
  }
  if (s3 ? (pin >= 26 && pin <= 32) : (pin >= 6 && pin <= 11))
  {
    return PinIssue::FlashPin;
  }
  if (s3 ? (pin == 43 || pin == 44) : (pin == 1 || pin == 3))
  {
    return PinIssue::ConsolePin;
  }
  if (!s3 && pin >= 34 && a.direction == PinDirection::Output)
  {
    return PinIssue::InputOnly;
  }
  for (size_t i = 0; i < count; i++)
  {
    if (i != index && assignments[i].pin == pin)
    {
      return PinIssue::Duplicate;
    }
  }
  if (s3 ? (pin == 0 || pin == 3 || pin == 45 || pin == 46)
         : (pin == 0 || pin == 2 || pin == 5 || pin == 12 || pin == 15))
  {
    return PinIssue::StrappingPin;
  }
  if (s3 && (pin == 19 || pin == 20))
  {
    return PinIssue::UsbPin;
  }
  if (s3 && pin >= 33 && pin <= 37)
  {
    return PinIssue::PsramPin;
  }
  return PinIssue::None;
}

bool pinIssueIsError(PinIssue issue)
{
  return issue != PinIssue::None && issue != PinIssue::StrappingPin &&
         issue != PinIssue::UsbPin && issue != PinIssue::PsramPin;
}

const char* pinIssueText(PinIssue issue)
{
  switch (issue)
  {
    case PinIssue::None: return "OK";
    case PinIssue::Missing: return "required pin is not assigned";
    case PinIssue::DoesNotExist: return "GPIO does not exist on this module";
    case PinIssue::FlashPin: return "GPIO is connected to the SPI flash";
    case PinIssue::ConsolePin: return "GPIO is used by the serial console";
    case PinIssue::InputOnly: return "GPIO is input only";
    case PinIssue::Duplicate: return "GPIO is assigned more than once";
    case PinIssue::StrappingPin: return "strapping pin, may affect booting";
    case PinIssue::UsbPin: return "native USB pin";
    case PinIssue::PsramPin: return "used by PSRAM on some modules";
  }
  return "unknown";
}
}  // namespace room
