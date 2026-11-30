#pragma once

// A radar attached to the local UART. Each model decodes its own frames and
// fills the common sensor state. No knowledge of networking or the web.

#include <Arduino.h>

#include "Ld2410Session.h"
#include "SensorModel.h"

namespace room
{
class LocalSensor
{
public:
  explicit LocalSensor(HardwareSerial& uart);
  virtual ~LocalSensor() = default;

  virtual void onByte(uint8_t byte, uint32_t nowMs) = 0;
  virtual void update(uint32_t nowMs) { session_.update(nowMs); }
  // Fills everything except SensorState::info.
  virtual void fill(SensorState& state) const = 0;
  // Read-only queries. Returns false while another command is running.
  virtual bool requestInfo(uint32_t nowMs) = 0;
  virtual bool infoComplete() const = 0;

  bool takeReport(ld2410::SessionReport& report) { return session_.takeReport(report); }
  bool commandBusy() const { return session_.busy(); }

protected:
  ld2410::Session session_;

private:
  static void writeToUart(const uint8_t* data, size_t length, void* context);
};
}  // namespace room
