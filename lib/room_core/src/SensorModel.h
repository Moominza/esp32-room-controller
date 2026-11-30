#pragma once

// Common, transport-neutral description of every sensor the gateway handles.
// Sensor-specific measurements stay in their own structures.

#include <stdint.h>

#include "Ld2410Types.h"
#include "Ld2450.h"

namespace room
{
enum class SensorModel : uint8_t
{
  Ld2410c = 0,
  Ld2450 = 1,
  Ld2410b = 2
};

enum class Transport : uint8_t
{
  Uart = 0,
  Ble = 1  // Phase 3; no driver yet
};

enum class CommStatus : uint8_t
{
  NeverSeen,
  Online,
  Offline
};

// A sensor that cannot be heard is Unavailable, never Clear.
enum class Presence : uint8_t
{
  Unavailable,
  Clear,
  Occupied
};

constexpr size_t kMaxSensors = 4;  // one local UART + three remote (planned)
constexpr size_t kNameSize = 33;   // 32 bytes + terminator

struct SensorInfo
{
  char id[32] = "";
  char name[kNameSize] = "";
  char room[kNameSize] = "";
  SensorModel model = SensorModel::Ld2450;
  Transport transport = Transport::Uart;
};

struct SensorStats
{
  uint32_t bytes = 0;
  uint32_t validFrames = 0;
  uint32_t invalidFrames = 0;
  uint32_t ackFrames = 0;
};

// LD2450 tracking-mode configuration. "confirmed" comes only from reading the
// mode back from the sensor, never from having sent a command.
struct TrackingStatus
{
  ld2410::TrackingMode requested = ld2410::TrackingMode::Unknown;
  ld2410::Outcome setOutcome = ld2410::Outcome::NotRun;
  ld2410::Outcome queryOutcome = ld2410::Outcome::NotRun;
  ld2410::Outcome firmwareOutcome = ld2410::Outcome::NotRun;
  ld2410::Outcome zoneOutcome = ld2410::Outcome::NotRun;
  ld2410::TrackingMode confirmed = ld2410::TrackingMode::Unknown;
  uint32_t confirmedMs = 0;
  ld2410::ZoneFilter zoneFilter;
  bool busy = false;  // a configuration session is running
};

struct SensorState
{
  SensorInfo info;
  CommStatus comm = CommStatus::NeverSeen;
  uint32_t lastUpdateMs = 0;  // millis() of the last valid measurement
  SensorStats stats;
  ld2410::FirmwareInfo firmware;
  int8_t outPin = -1;  // -1 = no OUT pin

  // Valid when info.model is an LD2410 variant and comm == Online.
  ld2410::Measurement ld2410;
  // Settings read from an LD2410; valid when parameters.valid.
  ld2410::Parameters parameters;
  ld2410::Resolution resolution = ld2410::Resolution::Unknown;

  // Valid when info.model == Ld2450 and comm == Online.
  ld2450::Frame ld2450;
  TrackingStatus tracking;
  uint32_t framesWithTargets[ld2450::kMaxTargets + 1] = {};

  bool online() const { return comm == CommStatus::Online; }
  Presence presence() const;
  bool moving() const;      // false unless online
  bool stationary() const;  // false unless online
};

// What a model can actually do; interfaces offer nothing beyond this.
struct Capabilities
{
  bool tracking;     // X/Y/speed targets and room zones
  bool distanceGates;  // gate energies and sensitivities
  bool outPin;
};

Capabilities capabilitiesOf(SensorModel model);
const char* modelName(SensorModel model);
// Accepts "LD2450", "LD2410C", "LD2410B" (any case).
bool parseModel(const char* text, SensorModel& out);
// Models that can be attached to the local UART.
bool isLocalUartModel(SensorModel model);
const char* transportName(Transport transport);
const char* commName(CommStatus comm);
const char* presenceName(Presence presence);
}  // namespace room
