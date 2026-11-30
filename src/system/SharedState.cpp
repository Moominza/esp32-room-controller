#include "SharedState.h"

namespace room
{
namespace
{
class Lock
{
public:
  Lock(SemaphoreHandle_t mutex, std::atomic<uint32_t>& worst) : mutex_(mutex)
  {
    const uint32_t before = micros();
    xSemaphoreTake(mutex_, portMAX_DELAY);
    const uint32_t waited = micros() - before;
    if (waited > worst) worst = waited;
  }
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
  capture_.begin();
}

bool SharedState::requestRadar(RadarRequest request)
{
  uint8_t none = 0;
  return radarRequest_.compare_exchange_strong(none, static_cast<uint8_t>(request));
}

void SharedState::publishSensing(const SensingDiagnostics& value, uint32_t loopStackFree)
{
  Lock lock(mutex_, maxLockWaitUs_);
  sensing_ = value;
  loopStackFree_ = loopStackFree;
}

SensingDiagnostics SharedState::sensing(uint32_t* loopStackFree) const
{
  Lock lock(mutex_, maxLockWaitUs_);
  if (loopStackFree != nullptr) *loopStackFree = loopStackFree_;
  return sensing_;
}

void SharedState::publishTrace(const ld2410::Trace& trace)
{
  Lock lock(mutex_, maxLockWaitUs_);
  trace_ = trace;
}

std::string SharedState::traceAsJson() const
{
  Lock lock(mutex_, maxLockWaitUs_);
  return traceJson(trace_);
}

void SharedState::publishSensors(const SensorState* sensors, size_t count)
{
  Lock lock(mutex_, maxLockWaitUs_);
  sensorCount_ = count < kMaxSensors ? count : kMaxSensors;
  for (size_t i = 0; i < sensorCount_; i++) sensors_[i] = sensors[i];
}

size_t SharedState::sensors(SensorState (&out)[kMaxSensors]) const
{
  Lock lock(mutex_, maxLockWaitUs_);
  for (size_t i = 0; i < sensorCount_; i++) out[i] = sensors_[i];
  return sensorCount_;
}

void SharedState::publishNetwork(const NetworkStatus& status)
{
  Lock lock(mutex_, maxLockWaitUs_);
  network_ = status;
}

NetworkStatus SharedState::network() const
{
  Lock lock(mutex_, maxLockWaitUs_);
  return network_;
}

void SharedState::setLayout(const RoomLayout& layout)
{
  Lock lock(mutex_, maxLockWaitUs_);
  layout_ = layout;
  layoutRevision_++;
}

RoomLayout SharedState::layout(uint32_t* revision) const
{
  Lock lock(mutex_, maxLockWaitUs_);
  if (revision != nullptr) *revision = layoutRevision_;
  return layout_;
}

void SharedState::setDevice(const DeviceSettings& device)
{
  Lock lock(mutex_, maxLockWaitUs_);
  device_ = device;
}

DeviceSettings SharedState::device() const
{
  Lock lock(mutex_, maxLockWaitUs_);
  return device_;
}

void SharedState::log(const char* text)
{
  Serial.printf("[event] %s\n", text);
  Lock lock(mutex_, maxLockWaitUs_);
  events_.add(millis(), text);
}

std::string SharedState::eventsAsJson() const
{
  Lock lock(mutex_, maxLockWaitUs_);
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
