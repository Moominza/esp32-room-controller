#pragma once

// The only data exchanged between the sensing loop (core 1) and the network
// task (core 0). Everything is passed by copy under a mutex.

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <atomic>
#include <string>

#include "ApiJson.h"
#include "config/SettingsStore.h"

namespace room
{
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
  EventLog events_;
  std::atomic<bool> restartRequested_{false};
  std::atomic<uint32_t> restartFromMs_{0};
  std::atomic<uint32_t> restartDelayMs_{0};
};
}  // namespace room
