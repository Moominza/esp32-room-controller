#pragma once

// Room plan, sensor mounting and rectangular detection zones.
//
// Room coordinates, in millimetres: origin at the top-left corner of the plan,
// x to the right (0..width), y downwards (0..depth).
// headingDeg is the direction the sensor faces, clockwise on the plan, with
// 0 = towards +y (a sensor on the top wall looking into the room).
// With heading 0 and mirrorX false, a positive sensor x is drawn to the right.
// Which physical side that is depends on how the module is mounted.

#include <stddef.h>
#include <stdint.h>

#include "Ld2450.h"
#include "SensorModel.h"

namespace room
{
constexpr size_t kMaxZones = 4;
constexpr int32_t kMinRoomMm = 500;
constexpr int32_t kMaxRoomMm = 20000;
constexpr int32_t kMinZoneMm = 100;

struct Zone
{
  bool enabled = false;
  char name[25] = "";
  int32_t x = 0;
  int32_t y = 0;
  int32_t width = 0;
  int32_t depth = 0;
};

struct RoomLayout
{
  int32_t widthMm = 4000;
  int32_t depthMm = 5000;
  int32_t sensorXMm = 2000;
  int32_t sensorYMm = 0;
  int16_t headingDeg = 0;
  bool mirrorX = false;
  Zone zones[kMaxZones];
};

struct Point
{
  int32_t x;
  int32_t y;
};

// Sensor-relative position (x lateral, y forward) to room coordinates.
Point toRoom(const RoomLayout& layout, int32_t sensorX, int32_t sensorY);
bool insideRoom(const RoomLayout& layout, Point point);
// Edges count as inside.
bool insideZone(const Zone& zone, Point point);

// Presence of one zone for the given sensor. Unavailable when the sensor is
// offline, is not a tracking sensor, or the zone is disabled.
Presence zonePresence(const RoomLayout& layout, size_t zone, const SensorState& sensor);

// Returns nullptr if valid, otherwise a message for the user.
const char* validateLayout(const RoomLayout& layout);
}  // namespace room
