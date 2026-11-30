#include "PinValidation.h"

namespace room
{
PinIssue checkPin(const PinAssignment* assignments, size_t count, size_t index)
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
  if (pin < 0 || pin > 39 || pin == 20 || pin == 24 || (pin >= 28 && pin <= 31))
  {
    return PinIssue::DoesNotExist;
  }
  if (pin >= 6 && pin <= 11)
  {
    return PinIssue::FlashPin;
  }
  if (pin == 1 || pin == 3)
  {
    return PinIssue::ConsolePin;
  }
  if (pin >= 34 && a.direction == PinDirection::Output)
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
  if (pin == 0 || pin == 2 || pin == 5 || pin == 12 || pin == 15)
  {
    return PinIssue::StrappingPin;
  }
  return PinIssue::None;
}

bool pinIssueIsError(PinIssue issue)
{
  return issue != PinIssue::None && issue != PinIssue::StrappingPin;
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
  }
  return "unknown";
}
}  // namespace room
