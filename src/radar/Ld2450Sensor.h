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

  void fill(SensorState& state) const override;
  // Reads firmware, tracking mode and sensor-side region filtering.
  bool requestInfo(uint32_t nowMs) override;
  bool infoComplete() const override;

  // Selects the mode, then reads it back.
  bool setTrackingMode(ld2410::TrackingMode mode, uint32_t nowMs);
  // As requestInfo, plus a MAC read to see which commands the module answers.
  bool queryStatus(uint32_t nowMs);
  void resetTargetCounts() { link_.resetTargetCounts(); }

protected:
  void onByte(uint8_t byte, uint32_t nowMs) override;
  void onUpdate(uint32_t nowMs) override;
  void onReport(const ld2410::SessionReport& report, uint32_t nowMs) override;

private:
  ld2450::Link link_;
  // Command replies use the LD2410 frame format.
  ld2410::Link replies_;
  TrackingStatus status_;
};
}  // namespace room
