#pragma once

#include "Ld2410Link.h"
#include "LocalSensor.h"

namespace room
{
class Ld2410Sensor : public LocalSensor
{
public:
  explicit Ld2410Sensor(HardwareSerial& uart);

  void fill(SensorState& state) const override;
  bool requestInfo(uint32_t nowMs) override;
  bool infoComplete() const override;
  bool setEngineeringMode(bool enabled, uint32_t nowMs);

protected:
  void onByte(uint8_t byte, uint32_t nowMs) override;
  void onUpdate(uint32_t nowMs) override;

private:
  ld2410::Link link_;
};
}  // namespace room
