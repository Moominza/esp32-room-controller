#pragma once

// The only data exchanged between the sensing loop (core 1) and the network
// task (core 0). Everything is passed by copy under a mutex.

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <atomic>
#include <string>

#include "ApiJson.h"
#include "Diagnostics.h"
#include "config/SettingsStore.h"
#include "system/CaptureLog.h"

namespace room
{
// Work for the sensing loop, requested by the console or the web page.
enum class RadarRequest : uint8_t
{
  None,
  TrackSingle,
  TrackMulti,
  TrackStatus,
  ResetCounts
};

class SharedState
{
public:
  void begin();

  void publishSensors(const SensorState* sensors, size_t count);
  size_t sensors(SensorState (&out)[kMaxSensors]) const;

  void publishNetwork(const NetworkStatus& status);
  NetworkStatus network() const;

  void setLayout(const RoomLayout& layout);
  RoomLayout layout(uint32_t* revision = nullptr) const;

  void setDevice(const DeviceSettings& device);
  DeviceSettings device() const;

  // Also printed on the serial console.
  void log(const char* text);
  std::string eventsAsJson() const;

  // One request can be waiting; returns false if another one already is.
  bool requestRadar(RadarRequest request);
  RadarRequest pendingRadar() const { return static_cast<RadarRequest>(radarRequest_.load()); }
  void clearRadarRequest() { radarRequest_ = 0; }

  void publishTrace(const ld2410::Trace& trace);
  std::string traceAsJson() const;

  CaptureLog& capture() { return capture_; }

  void publishSensing(const SensingDiagnostics& value, uint32_t loopStackFree);
  SensingDiagnostics sensing(uint32_t* loopStackFree) const;
  // Longest time any task has waited for the mutex.
  uint32_t maxLockWaitUs() const { return maxLockWaitUs_; }

  // The sensing loop performs the restart once the delay has passed.
  void requestRestart(uint32_t delayMs);
  bool restartDue(uint32_t nowMs) const;

private:
  SemaphoreHandle_t mutex_ = nullptr;
  SensorState sensors_[kMaxSensors];
  size_t sensorCount_ = 0;
  NetworkStatus network_;
  RoomLayout layout_;
  uint32_t layoutRevision_ = 1;
  DeviceSettings device_;
  ld2410::Trace trace_;
  CaptureLog capture_;
  SensingDiagnostics sensing_;
  uint32_t loopStackFree_ = 0;
  mutable std::atomic<uint32_t> maxLockWaitUs_{0};
  std::atomic<uint8_t> radarRequest_{0};
  EventLog events_;
  std::atomic<bool> restartRequested_{false};
  std::atomic<uint32_t> restartFromMs_{0};
  std::atomic<uint32_t> restartDelayMs_{0};
};
}  // namespace room
