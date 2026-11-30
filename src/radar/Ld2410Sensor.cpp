#include "Ld2410Sensor.h"

#include "BoardConfig.h"

namespace room
{
Ld2410Sensor::Ld2410Sensor(HardwareSerial& uart) : LocalSensor(uart), link_(board::kRadarTimeoutMs)
{
}

void Ld2410Sensor::onByte(uint8_t byte, uint32_t nowMs)
{
  link_.push(byte);
  ld2410::LinkEvent event;
  while ((event = link_.next(nowMs)) != ld2410::LinkEvent::None)
  {
    if (event == ld2410::LinkEvent::Ack)
    {
      session_.onAck(link_.ack(), nowMs);
    }
  }
}

void Ld2410Sensor::update(uint32_t nowMs)
{
  link_.update(nowMs);
  LocalSensor::update(nowMs);
}

void Ld2410Sensor::fill(SensorState& state) const
{
  state.comm = link_.online()          ? CommStatus::Online
               : link_.everReceived() ? CommStatus::Offline
                                      : CommStatus::NeverSeen;
  state.lastUpdateMs = link_.lastDataMs();
  state.stats.bytes = link_.bytesReceived();
  state.stats.validFrames = link_.validDataFrames();
  state.stats.invalidFrames = link_.invalidFrames();
  state.stats.ackFrames = link_.validAckFrames();
  state.ld2410 = link_.measurement();
  state.firmware = session_.firmware();
  state.parameters = session_.parameters();
  state.resolution = session_.resolution();
}

bool Ld2410Sensor::requestInfo(uint32_t nowMs)
{
  const ld2410::Operation operations[] = {ld2410::Operation::ReadFirmware,
                                          ld2410::Operation::ReadParameters,
                                          ld2410::Operation::ReadResolution};
  return session_.start(operations, 3, nowMs);
}

bool Ld2410Sensor::infoComplete() const
{
  return session_.firmware().valid && session_.parameters().valid;
}

bool Ld2410Sensor::setEngineeringMode(bool enabled, uint32_t nowMs)
{
  const ld2410::Operation operation =
      enabled ? ld2410::Operation::EngineeringOn : ld2410::Operation::EngineeringOff;
  return session_.start(&operation, 1, nowMs);
}
}  // namespace room
