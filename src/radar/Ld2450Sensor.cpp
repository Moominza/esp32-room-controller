#include "Ld2450Sensor.h"

#include "BoardConfig.h"

namespace room
{
using ld2410::Operation;
using ld2410::Outcome;
using ld2410::TrackingMode;

Ld2450Sensor::Ld2450Sensor(HardwareSerial& uart)
    : LocalSensor(uart), link_(board::kRadarTimeoutMs), replies_(board::kRadarTimeoutMs)
{
}

void Ld2450Sensor::onByte(uint8_t byte, uint32_t nowMs)
{
  link_.push(byte, nowMs);
  replies_.push(byte);
  ld2410::LinkEvent event;
  while ((event = replies_.next(nowMs)) != ld2410::LinkEvent::None)
  {
    if (event == ld2410::LinkEvent::Ack)
    {
      session_.onAck(replies_.ack(), nowMs);
    }
  }
}

void Ld2450Sensor::onUpdate(uint32_t nowMs)
{
  link_.update(nowMs);
  // A sensor that dropped out may come back in a different mode.
  if (!link_.online() && !session_.busy())
  {
    status_.confirmed = TrackingMode::Unknown;
  }
}

void Ld2450Sensor::onReport(const ld2410::SessionReport& report, uint32_t nowMs)
{
  const auto includes = [&report](Operation operation) {
    for (size_t i = 0; i < report.operationCount; i++)
    {
      if (report.operations[i] == operation) return true;
    }
    return false;
  };
  const auto result = [&report](Operation operation) {
    return report.enteredConfig ? report.outcomeOf(operation) : Outcome::NoReply;
  };

  if (includes(Operation::SetSingleTarget)) status_.setOutcome = result(Operation::SetSingleTarget);
  if (includes(Operation::SetMultiTarget)) status_.setOutcome = result(Operation::SetMultiTarget);
  if (includes(Operation::ReadTrackingMode))
  {
    status_.queryOutcome = result(Operation::ReadTrackingMode);
    const bool ok = status_.queryOutcome == Outcome::Ok;
    status_.confirmed = ok ? session_.trackingMode() : TrackingMode::Unknown;
    status_.confirmedMs = nowMs;
  }
  if (includes(Operation::ReadFirmware)) status_.firmwareOutcome = result(Operation::ReadFirmware);
  if (includes(Operation::ReadZoneFilter))
  {
    status_.zoneOutcome = result(Operation::ReadZoneFilter);
    status_.zoneFilter =
        status_.zoneOutcome == Outcome::Ok ? session_.zoneFilter() : ld2410::ZoneFilter();
  }
}

void Ld2450Sensor::fill(SensorState& state) const
{
  state.comm = link_.online()          ? CommStatus::Online
               : link_.everReceived() ? CommStatus::Offline
                                      : CommStatus::NeverSeen;
  state.lastUpdateMs = link_.lastFrameMs();
  state.stats.bytes = link_.bytesReceived();
  state.stats.validFrames = link_.validFrames();
  state.stats.invalidFrames = link_.invalidFrames();
  state.stats.ackFrames = replies_.validAckFrames();
  state.ld2450 = link_.frame();
  state.firmware = session_.firmware();
  state.tracking = status_;
  state.tracking.busy = session_.busy();
  for (uint8_t i = 0; i <= ld2450::kMaxTargets; i++)
  {
    state.framesWithTargets[i] = link_.framesWithTargets(i);
  }
}

bool Ld2450Sensor::requestInfo(uint32_t nowMs)
{
  const Operation operations[] = {Operation::ReadFirmware, Operation::ReadTrackingMode,
                                  Operation::ReadZoneFilter};
  return startSession(operations, 3, nowMs);
}

bool Ld2450Sensor::queryStatus(uint32_t nowMs)
{
  const Operation operations[] = {Operation::ReadFirmware, Operation::ReadTrackingMode,
                                  Operation::ReadZoneFilter, Operation::ReadMac};
  return startSession(operations, 4, nowMs);
}

bool Ld2450Sensor::infoComplete() const
{
  return session_.firmware().valid && status_.confirmed != TrackingMode::Unknown;
}

bool Ld2450Sensor::setTrackingMode(TrackingMode mode, uint32_t nowMs)
{
  if (mode == TrackingMode::Unknown) return false;
  const Operation operations[] = {mode == TrackingMode::Single ? Operation::SetSingleTarget
                                                               : Operation::SetMultiTarget,
                                  Operation::ReadTrackingMode};
  if (!startSession(operations, 2, nowMs)) return false;
  // Whatever was confirmed before no longer holds.
  status_.requested = mode;
  status_.setOutcome = Outcome::NotRun;
  status_.queryOutcome = Outcome::NotRun;
  status_.confirmed = TrackingMode::Unknown;
  return true;
}
}  // namespace room
