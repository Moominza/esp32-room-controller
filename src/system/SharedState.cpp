#include "SharedState.h"

namespace room
{
namespace
{
class Lock
{
public:
  explicit Lock(SemaphoreHandle_t mutex) : mutex_(mutex) { xSemaphoreTake(mutex_, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mutex_); }
  Lock(const Lock&) = delete;
  Lock& operator=(const Lock&) = delete;

private:
  SemaphoreHandle_t mutex_;
};
}  // namespace

void SharedState::begin()
{
  mutex_ = xSemaphoreCreateMutex();
}

void SharedState::publishSensors(const SensorState* sensors, size_t count)
{
  Lock lock(mutex_);
  sensorCount_ = count < kMaxSensors ? count : kMaxSensors;
  for (size_t i = 0; i < sensorCount_; i++) sensors_[i] = sensors[i];
}

size_t SharedState::sensors(SensorState (&out)[kMaxSensors]) const
{
  Lock lock(mutex_);
  for (size_t i = 0; i < sensorCount_; i++) out[i] = sensors_[i];
  return sensorCount_;
}

void SharedState::publishNetwork(const NetworkStatus& status)
{
  Lock lock(mutex_);
  network_ = status;
}

NetworkStatus SharedState::network() const
{
  Lock lock(mutex_);
  return network_;
}

void SharedState::setLayout(const RoomLayout& layout)
{
  Lock lock(mutex_);
  layout_ = layout;
  layoutRevision_++;
}

RoomLayout SharedState::layout(uint32_t* revision) const
{
  Lock lock(mutex_);
  if (revision != nullptr) *revision = layoutRevision_;
  return layout_;
}

void SharedState::setDevice(const DeviceSettings& device)
{
  Lock lock(mutex_);
  device_ = device;
}

DeviceSettings SharedState::device() const
{
  Lock lock(mutex_);
  return device_;
}

void SharedState::log(const char* text)
{
  Serial.printf("[event] %s\n", text);
  Lock lock(mutex_);
  events_.add(millis(), text);
}

std::string SharedState::eventsAsJson() const
{
  Lock lock(mutex_);
  return eventsJson(events_);
}

void SharedState::requestRestart(uint32_t delayMs)
{
  restartFromMs_ = millis();
  restartDelayMs_ = delayMs;
  restartRequested_ = true;
}

bool SharedState::restartDue(uint32_t nowMs) const
{
  return restartRequested_ && nowMs - restartFromMs_ >= restartDelayMs_;
}
}  // namespace room
