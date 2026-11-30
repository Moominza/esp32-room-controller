#pragma once

// Owns the modules and schedules them without blocking.

#include "console/SerialConsole.h"
#include "radar/RadarDriver.h"

namespace room
{
class AppController
{
public:
  AppController() : console_(radar_) {}

  void begin();
  void update();

private:
  RadarDriver radar_;
  SerialConsole console_;

  uint32_t lastLiveMs_ = 0;
  uint32_t lastHintMs_ = 0;
  uint32_t lastInfoAttemptMs_ = 0;
  uint8_t infoAttempts_ = 0;
  uint8_t lastTargetState_ = 0;
  bool wasOnline_ = false;

  void reportRadarChanges(uint32_t nowMs);
  void readRadarInfoWhenNeeded(uint32_t nowMs);
};
}  // namespace room
