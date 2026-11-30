#pragma once

// Owns the radar UART and the driver selected for it.

#include <Arduino.h>

#include "Ld2410Sensor.h"
#include "Ld2450Sensor.h"
#include "system/CaptureLog.h"

namespace room
{
class RadarManager
{
public:
  explicit RadarManager(CaptureLog& capture);

  void begin(SensorModel model);
  // Returns the number of bytes that were waiting.
  size_t update(uint32_t nowMs);
  uint32_t uartOverflows() const { return uartOverflows_; }
  uint32_t uartErrors() const { return uartErrors_; }

  SensorModel model() const { return model_; }
  LocalSensor& sensor() { return *active_; }
  // nullptr unless an LD2410 is selected.
  Ld2410Sensor* ld2410() { return active_ == &ld2410_ ? &ld2410_ : nullptr; }
  // nullptr unless an LD2450 is selected.
  Ld2450Sensor* ld2450() { return active_ == &ld2450_ ? &ld2450_ : nullptr; }
  // Fills everything except SensorState::info.
  void fill(SensorState& state) const;

  // Diagnostics: record the next received bytes as they arrive.
  static constexpr size_t kRawCapacity = 256;
  void startRawCapture(uint32_t nowMs);
  // True once, when the buffer is full or the capture has run for one second.
  bool takeRawCapture(uint32_t nowMs, const uint8_t*& data, size_t& length);

private:
  CaptureLog& capture_;
  HardwareSerial uart_;
  Ld2410Sensor ld2410_;
  Ld2450Sensor ld2450_;
  LocalSensor* active_;
  SensorModel model_ = SensorModel::Ld2450;
  uint8_t raw_[kRawCapacity] = {};
  size_t rawLength_ = 0;
  uint32_t rawStartMs_ = 0;
  bool rawActive_ = false;
  volatile uint32_t uartOverflows_ = 0;  // written by the UART event task
  volatile uint32_t uartErrors_ = 0;
};
}  // namespace room
