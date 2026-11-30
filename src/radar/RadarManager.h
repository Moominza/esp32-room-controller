#pragma once

// Owns the radar UART and the driver selected for it.

#include <Arduino.h>

#include "Ld2410Sensor.h"
#include "Ld2450Sensor.h"

namespace room
{
class RadarManager
{
public:
  RadarManager();

  void begin(SensorModel model);
  void update(uint32_t nowMs);

  SensorModel model() const { return model_; }
  LocalSensor& sensor() { return *active_; }
  // nullptr unless an LD2410 is selected.
  Ld2410Sensor* ld2410() { return active_ == &ld2410_ ? &ld2410_ : nullptr; }
  // Fills everything except SensorState::info.
  void fill(SensorState& state) const;

  // Diagnostics: record the next received bytes as they arrive.
  static constexpr size_t kRawCapacity = 256;
  void startRawCapture(uint32_t nowMs);
  // True once, when the buffer is full or the capture has run for one second.
  bool takeRawCapture(uint32_t nowMs, const uint8_t*& data, size_t& length);

private:
  HardwareSerial uart_;
  Ld2410Sensor ld2410_;
  Ld2450Sensor ld2450_;
  LocalSensor* active_;
  SensorModel model_ = SensorModel::Ld2450;
  uint8_t raw_[kRawCapacity] = {};
  size_t rawLength_ = 0;
  uint32_t rawStartMs_ = 0;
  bool rawActive_ = false;
};
}  // namespace room
