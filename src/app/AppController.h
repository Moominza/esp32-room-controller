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
  AppController() : radar_(shared_.capture()), console_(radar_, shared_) {}

  void begin();
  void update();

private:
  SharedState shared_;  // declared first: the radar manager records into it
  RadarManager radar_;
  SerialConsole console_;
  SensorState sensor_;

  uint32_t lastPublishMs_ = 0;
  uint32_t lastReadUs_ = 0;
  uint32_t lastDiagnosticsMs_ = 0;
  SensingDiagnostics diagnostics_;
  uint32_t lastLiveMs_ = 0;
  uint32_t lastHintMs_ = 0;
  uint32_t lastInfoAttemptMs_ = 0;
  uint8_t infoAttempts_ = 0;
  bool sensorAnswered_ = false;  // a configuration session was accepted
  ld2410::TrackingMode preferredMode_ = ld2410::TrackingMode::Unknown;
  bool preferenceApplied_ = false;
  CommStatus lastComm_ = CommStatus::NeverSeen;
  Presence lastPresence_ = Presence::Unavailable;
  Presence lastZones_[kMaxZones] = {};

  void refreshSensor();
  void reportChanges(uint32_t nowMs);
  void readSensorInfoWhenNeeded(uint32_t nowMs);
  void runRadarRequest(uint32_t nowMs);
  void handleReport(const ld2410::SessionReport& report);
};
}  // namespace room
