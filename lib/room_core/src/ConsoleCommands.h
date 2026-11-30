#pragma once

// Serial console line assembly and command parsing (hardware independent).

#include <stddef.h>

namespace room
{
enum class Command
{
  Empty,
  Help,
  Status,
  Radar,
  Config,
  EngineeringOn,
  EngineeringOff,
  Gates,
  Raw,
  Sensor,
  SensorLd2450,
  SensorLd2410c,
  Zones,
  TrackSingle,
  TrackMulti,
  TrackStatus,
  Key,
  Wifi,
  Mqtt,
  Restart,
  Unknown
};

// Case-insensitive; surrounding and repeated spaces are ignored.
Command parseCommand(const char* line);

class LineBuffer
{
public:
  static constexpr size_t kCapacity = 64;

  // Returns true when a line is complete. Over-long lines are dropped whole.
  bool push(char c);
  const char* line() const { return line_; }

private:
  char line_[kCapacity] = {};
  size_t length_ = 0;
  bool overflow_ = false;
};
}  // namespace room
