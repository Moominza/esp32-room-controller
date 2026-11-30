#pragma once

// Owns the modules and runs the sensing loop without blocking.

#include "console/SerialConsole.h"
#include "radar/RadarManager.h"
#include "system/SharedState.h"

namespace room
{
class AppController
{
public:
  AppController() : console_(radar_, shared_) {}

  void begin();
  void update();

private:
  RadarManager radar_;
  SharedState shared_;
  SerialConsole console_;
  SensorState sensor_;

  uint32_t lastPublishMs_ = 0;
  uint32_t lastLiveMs_ = 0;
  uint32_t lastHintMs_ = 0;
  uint32_t lastInfoAttemptMs_ = 0;
  uint8_t infoAttempts_ = 0;
  CommStatus lastComm_ = CommStatus::NeverSeen;
  Presence lastPresence_ = Presence::Unavailable;
  Presence lastZones_[kMaxZones] = {};

  void refreshSensor();
  void reportChanges(uint32_t nowMs);
  void readSensorInfoWhenNeeded(uint32_t nowMs);
};
}  // namespace room
