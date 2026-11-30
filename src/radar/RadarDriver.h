#pragma once

// Binds the portable LD2410 protocol layer to an ESP32 hardware UART.
// Has no knowledge of networking or user interfaces.

#include <Arduino.h>

#include "Ld2410Link.h"
#include "Ld2410Session.h"

namespace room
{
class RadarDriver
{
public:
  RadarDriver();

  void begin(uint32_t nowMs);
  void update(uint32_t nowMs);

  // Both return false while another radar command is in progress.
  bool requestInfo(uint32_t nowMs);
  bool setEngineeringMode(bool enabled, uint32_t nowMs);
  bool takeReport(ld2410::SessionReport& report) { return session_.takeReport(report); }
  bool commandBusy() const { return session_.busy(); }

  const ld2410::Link& link() const { return link_; }
  const ld2410::FirmwareInfo& firmware() const { return session_.firmware(); }
  const ld2410::Parameters& parameters() const { return session_.parameters(); }
  ld2410::Resolution resolution() const { return session_.resolution(); }

  // Level of the radar OUT pin, or -1 if no pin is configured.
  int outPinLevel() const;

private:
  HardwareSerial uart_;
  ld2410::Link link_;
  ld2410::Session session_;

  static void writeToUart(const uint8_t* data, size_t length, void* context);
};
}  // namespace room
