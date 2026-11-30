#pragma once

#include "Ld2410Link.h"
#include "Ld2450.h"
#include "LocalSensor.h"

namespace room
{
class Ld2450Sensor : public LocalSensor
{
public:
  explicit Ld2450Sensor(HardwareSerial& uart);

  void onByte(uint8_t byte, uint32_t nowMs) override;
  void update(uint32_t nowMs) override;
  void fill(SensorState& state) const override;
  bool requestInfo(uint32_t nowMs) override;
  bool infoComplete() const override;

private:
  ld2450::Link link_;
  // Command replies use the LD2410 frame format.
  ld2410::Link replies_;
};
}  // namespace room
