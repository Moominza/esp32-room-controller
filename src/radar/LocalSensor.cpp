#include "LocalSensor.h"

namespace room
{
namespace
{
// The sensor sends no data while being configured, so a session in which
// commands go unanswered shows as a short outage.
constexpr uint32_t kAckTimeoutMs = 400;
constexpr uint32_t kCommandGapMs = 100;
}  // namespace

LocalSensor::LocalSensor(HardwareSerial& uart)
    : session_(&LocalSensor::writeToUart, this, kAckTimeoutMs, kCommandGapMs), uart_(uart)
{
}

void LocalSensor::writeToUart(const uint8_t* data, size_t length, void* context)
{
  LocalSensor& self = *static_cast<LocalSensor*>(context);
  self.trace_.transmit(self.nowMs_, data, length);
  self.uart_.write(data, length);
}

bool LocalSensor::startSession(const ld2410::Operation* operations, size_t count, uint32_t nowMs)
{
  if (session_.busy()) return false;
  nowMs_ = nowMs;
  trace_.clear();
  return session_.start(operations, count, nowMs);
}

void LocalSensor::receive(uint8_t byte, uint32_t nowMs)
{
  nowMs_ = nowMs;
  if (session_.busy()) trace_.receive(nowMs, byte);
  onByte(byte, nowMs);
}

void LocalSensor::update(uint32_t nowMs)
{
  nowMs_ = nowMs;
  session_.update(nowMs);
  ld2410::SessionReport report;
  if (session_.takeReport(report))
  {
    onReport(report, nowMs);
    report_ = report;
    reportPending_ = true;
  }
  onUpdate(nowMs);
}

bool LocalSensor::takeReport(ld2410::SessionReport& report)
{
  if (!reportPending_) return false;
  reportPending_ = false;
  report = report_;
  return true;
}
}  // namespace room
