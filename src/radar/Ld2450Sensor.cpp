#include "Ld2450Sensor.h"

#include "BoardConfig.h"

namespace room
{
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

void Ld2450Sensor::update(uint32_t nowMs)
{
  link_.update(nowMs);
  LocalSensor::update(nowMs);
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
  state.trackingMode = session_.trackingMode();
}

bool Ld2450Sensor::requestInfo(uint32_t nowMs)
{
  const ld2410::Operation operations[] = {ld2410::Operation::ReadFirmware,
                                          ld2410::Operation::ReadTrackingMode};
  return session_.start(operations, 2, nowMs);
}

bool Ld2450Sensor::infoComplete() const
{
  return session_.firmware().valid && session_.trackingMode() != ld2410::TrackingMode::Unknown;
}
}  // namespace room
