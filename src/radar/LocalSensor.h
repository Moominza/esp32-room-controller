#pragma once

// A radar attached to the local UART. Each model decodes its own frames and
// fills the common sensor state. No knowledge of networking or the web.

#include <Arduino.h>

#include "Ld2410Session.h"
#include "Ld2410Trace.h"
#include "SensorModel.h"

namespace room
{
class LocalSensor
{
public:
  explicit LocalSensor(HardwareSerial& uart);
  virtual ~LocalSensor() = default;

  void receive(uint8_t byte, uint32_t nowMs);
  void update(uint32_t nowMs);

  // Fills everything except SensorState::info.
  virtual void fill(SensorState& state) const = 0;
  // Read-only queries. Returns false while another command is running.
  virtual bool requestInfo(uint32_t nowMs) = 0;
  virtual bool infoComplete() const = 0;

  // True once after each configuration session.
  bool takeReport(ld2410::SessionReport& report);
  bool commandBusy() const { return session_.busy(); }
  // Bytes exchanged during the latest session.
  const ld2410::Trace& trace() const { return trace_; }

protected:
  ld2410::Session session_;

  bool startSession(const ld2410::Operation* operations, size_t count, uint32_t nowMs);
  virtual void onByte(uint8_t byte, uint32_t nowMs) = 0;
  virtual void onUpdate(uint32_t nowMs) = 0;
  virtual void onReport(const ld2410::SessionReport&, uint32_t) {}

private:
  HardwareSerial& uart_;
  ld2410::Trace trace_;
  ld2410::SessionReport report_;
  uint32_t nowMs_ = 0;
  bool reportPending_ = false;

  static void writeToUart(const uint8_t* data, size_t length, void* context);
};
}  // namespace room
