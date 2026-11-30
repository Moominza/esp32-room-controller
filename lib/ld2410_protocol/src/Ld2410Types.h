#pragma once

// Plain data types for the HLK-LD2410C serial protocol. No Arduino dependency.

#include <stddef.h>
#include <stdint.h>

namespace ld2410
{
constexpr uint8_t kMaxGates = 9;  // G0..G8

// Target state byte of a data frame.
constexpr uint8_t kStateNone = 0;
constexpr uint8_t kStateMoving = 1;
constexpr uint8_t kStateStationary = 2;
constexpr uint8_t kStateBoth = 3;
// Values 4..6 report auto-threshold progress on newer firmware.

struct Measurement
{
  uint8_t targetState = kStateNone;
  bool engineering = false;

  uint16_t movingDistanceCm = 0;
  uint8_t movingEnergy = 0;
  uint16_t stationaryDistanceCm = 0;
  uint8_t stationaryEnergy = 0;
  uint16_t detectionDistanceCm = 0;

  // Engineering mode only; counts are zero in basic mode.
  uint8_t movingGateCount = 0;
  uint8_t stationaryGateCount = 0;
  uint8_t movingGateEnergy[kMaxGates] = {};
  uint8_t stationaryGateEnergy[kMaxGates] = {};

  // Extra engineering bytes reported by LD2410B/C firmware.
  bool hasAuxData = false;
  uint8_t lightLevel = 0;
  uint8_t outPinState = 0;

  bool moving() const { return targetState == kStateMoving || targetState == kStateBoth; }
  bool stationary() const { return targetState == kStateStationary || targetState == kStateBoth; }
  bool presence() const { return moving() || stationary(); }
};

struct FirmwareInfo
{
  bool valid = false;
  uint16_t type = 0;
  uint8_t major = 0;
  uint8_t minor = 0;
  uint32_t build = 0;
};

struct Parameters
{
  bool valid = false;
  uint8_t maxGate = 0;
  uint8_t maxMovingGate = 0;
  uint8_t maxStationaryGate = 0;
  uint8_t movingSensitivity[kMaxGates] = {};
  uint8_t stationarySensitivity[kMaxGates] = {};
  uint16_t timeoutSeconds = 0;
};

enum class Resolution : uint8_t
{
  Unknown,
  Cm75,
  Cm20
};

// LD2450 tracking mode (that sensor shares the command protocol).
enum class TrackingMode : uint8_t
{
  Unknown,
  Single,
  Multi
};

// What became of one command.
enum class Outcome : uint8_t
{
  NotRun,    // never sent, or still waiting
  Ok,        // acknowledged with success
  Refused,   // acknowledged with a failure status
  BadReply,  // acknowledged, but the data could not be decoded
  NoReply
};

// LD2450 sensor-side region filtering (read only here).
struct ZoneFilter
{
  bool valid = false;
  uint16_t type = 0;           // 0 off, 1 detect only inside, 2 ignore inside
  int16_t regions[3][4] = {};  // x1, y1, x2, y2 in mm; all zero = unused
};
}  // namespace ld2410
