#include "RoomLayout.h"

#include <math.h>

#include "SettingsValidation.h"

namespace room
{
Point toRoom(const RoomLayout& layout, int32_t sensorX, int32_t sensorY)
{
  const float radians = layout.headingDeg * 0.01745329252f;
  const float c = cosf(radians);
  const float s = sinf(radians);
  const float lateral = static_cast<float>(layout.mirrorX ? -sensorX : sensorX);
  const float forward = static_cast<float>(sensorY);
  // right = (cos, sin), forward = (-sin, cos)
  Point point;
  point.x = layout.sensorXMm + static_cast<int32_t>(lroundf(c * lateral - s * forward));
  point.y = layout.sensorYMm + static_cast<int32_t>(lroundf(s * lateral + c * forward));
  return point;
}

bool insideRoom(const RoomLayout& layout, Point point)
{
  return point.x >= 0 && point.x <= layout.widthMm && point.y >= 0 && point.y <= layout.depthMm;
}

bool insideZone(const Zone& zone, Point point)
{
  return point.x >= zone.x && point.x <= zone.x + zone.width && point.y >= zone.y &&
         point.y <= zone.y + zone.depth;
}

Presence zonePresence(const RoomLayout& layout, size_t index, const SensorState& sensor)
{
  if (index >= kMaxZones || !layout.zones[index].enabled || !sensor.online() ||
      !capabilitiesOf(sensor.info.model).tracking)
  {
    return Presence::Unavailable;
  }
  for (const ld2450::Target& target : sensor.ld2450.targets)
  {
    if (target.present && insideZone(layout.zones[index], toRoom(layout, target.xMm, target.yMm)))
    {
      return Presence::Occupied;
    }
  }
  return Presence::Clear;
}

const char* validateLayout(const RoomLayout& layout)
{
  if (layout.widthMm < kMinRoomMm || layout.widthMm > kMaxRoomMm ||
      layout.depthMm < kMinRoomMm || layout.depthMm > kMaxRoomMm)
  {
    return "Room width and depth must be between 0.5 and 20 m";
  }
  if (layout.sensorXMm < 0 || layout.sensorXMm > layout.widthMm || layout.sensorYMm < 0 ||
      layout.sensorYMm > layout.depthMm)
  {
    return "The sensor must be inside the room";
  }
  if (layout.headingDeg < 0 || layout.headingDeg > 359)
  {
    return "Heading must be between 0 and 359 degrees";
  }
  for (const Zone& zone : layout.zones)
  {
    if (!zone.enabled) continue;
    if (!validName(zone.name))
    {
      return "Each enabled zone needs a name of up to 24 characters";
    }
    if (zone.width < kMinZoneMm || zone.depth < kMinZoneMm)
    {
      return "Zones must be at least 0.1 m wide and deep";
    }
    // Written without sums so that large values cannot overflow.
    if (zone.x < 0 || zone.y < 0 || zone.width > layout.widthMm || zone.depth > layout.depthMm ||
        zone.x > layout.widthMm - zone.width || zone.y > layout.depthMm - zone.depth)
    {
      return "Zones must fit inside the room";
    }
  }
  return nullptr;
}
}  // namespace room
