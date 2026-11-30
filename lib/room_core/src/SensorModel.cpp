#include "SensorModel.h"

#include <ctype.h>

namespace room
{
namespace
{
bool equalsIgnoreCase(const char* a, const char* b)
{
  while (*a != '\0' && *b != '\0')
  {
    if (toupper(static_cast<unsigned char>(*a)) != toupper(static_cast<unsigned char>(*b)))
    {
      return false;
    }
    a++;
    b++;
  }
  return *a == *b;
}
}  // namespace

Presence SensorState::presence() const
{
  if (!online())
  {
    return Presence::Unavailable;
  }
  const bool occupied =
      info.model == SensorModel::Ld2450 ? ld2450.targetCount() > 0 : ld2410.presence();
  return occupied ? Presence::Occupied : Presence::Clear;
}

bool SensorState::moving() const
{
  if (!online()) return false;
  return info.model == SensorModel::Ld2450 ? ld2450.anyMoving() : ld2410.moving();
}

bool SensorState::stationary() const
{
  if (!online()) return false;
  return info.model == SensorModel::Ld2450 ? ld2450.anyStationary() : ld2410.stationary();
}

Capabilities capabilitiesOf(SensorModel model)
{
  if (model == SensorModel::Ld2450)
  {
    return {true, false, false};
  }
  return {false, true, true};
}

const char* modelName(SensorModel model)
{
  switch (model)
  {
    case SensorModel::Ld2410c: return "LD2410C";
    case SensorModel::Ld2450: return "LD2450";
    case SensorModel::Ld2410b: return "LD2410B";
  }
  return "unknown";
}

bool parseModel(const char* text, SensorModel& out)
{
  if (text == nullptr) return false;
  const SensorModel models[] = {SensorModel::Ld2410c, SensorModel::Ld2450, SensorModel::Ld2410b};
  for (SensorModel model : models)
  {
    if (equalsIgnoreCase(text, modelName(model)))
    {
      out = model;
      return true;
    }
  }
  return false;
}

bool isLocalUartModel(SensorModel model)
{
  return model == SensorModel::Ld2410c || model == SensorModel::Ld2450;
}

const char* transportName(Transport transport)
{
  return transport == Transport::Uart ? "UART" : "Bluetooth";
}

const char* commName(CommStatus comm)
{
  switch (comm)
  {
    case CommStatus::NeverSeen: return "never_seen";
    case CommStatus::Online: return "online";
    case CommStatus::Offline: return "offline";
  }
  return "offline";
}

const char* presenceName(Presence presence)
{
  switch (presence)
  {
    case Presence::Unavailable: return "unavailable";
    case Presence::Clear: return "clear";
    case Presence::Occupied: return "occupied";
  }
  return "unavailable";
}
}  // namespace room
