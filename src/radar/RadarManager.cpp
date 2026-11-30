#include "RadarManager.h"

#include "BoardConfig.h"

namespace room
{
namespace
{
// Upper bound per update() so a busy UART cannot starve the rest of the loop.
constexpr int kMaxBytesPerUpdate = 512;
// The sensor sends no data while being configured. Keep a read in which two
// commands go unanswered shorter than the offline timeout (1.5 s).
constexpr uint32_t kAckTimeoutMs = 400;
constexpr uint32_t kCommandGapMs = 100;
}  // namespace

LocalSensor::LocalSensor(HardwareSerial& uart)
    : session_(&LocalSensor::writeToUart, &uart, kAckTimeoutMs, kCommandGapMs)
{
}

void LocalSensor::writeToUart(const uint8_t* data, size_t length, void* context)
{
  static_cast<HardwareSerial*>(context)->write(data, length);
}

RadarManager::RadarManager()
    : uart_(board::kRadarUartNumber), ld2410_(uart_), ld2450_(uart_), active_(&ld2450_)
{
}

void RadarManager::begin(SensorModel model)
{
  model_ = model;
  active_ = model == SensorModel::Ld2450 ? static_cast<LocalSensor*>(&ld2450_)
                                         : static_cast<LocalSensor*>(&ld2410_);
  if (capabilitiesOf(model).outPin && board::kRadarOutPin >= 0)
  {
    pinMode(board::kRadarOutPin, INPUT_PULLDOWN);
  }
  uart_.setRxBufferSize(board::kRadarRxBufferBytes);
  uart_.begin(board::kRadarBaud, SERIAL_8N1, board::kRadarRxPin, board::kRadarTxPin);
}

void RadarManager::update(uint32_t nowMs)
{
  for (int i = 0; i < kMaxBytesPerUpdate && uart_.available() > 0; i++)
  {
    const uint8_t byte = static_cast<uint8_t>(uart_.read());
    if (rawActive_ && rawLength_ < kRawCapacity)
    {
      raw_[rawLength_++] = byte;
    }
    active_->onByte(byte, nowMs);
  }
  active_->update(nowMs);
}

void RadarManager::fill(SensorState& state) const
{
  active_->fill(state);
  state.outPin = -1;
  if (capabilitiesOf(model_).outPin && board::kRadarOutPin >= 0)
  {
    state.outPin = static_cast<int8_t>(digitalRead(board::kRadarOutPin));
  }
}

void RadarManager::startRawCapture(uint32_t nowMs)
{
  rawLength_ = 0;
  rawStartMs_ = nowMs;
  rawActive_ = true;
}

bool RadarManager::takeRawCapture(uint32_t nowMs, const uint8_t*& data, size_t& length)
{
  if (!rawActive_ || (rawLength_ < kRawCapacity && nowMs - rawStartMs_ < 1000))
  {
    return false;
  }
  rawActive_ = false;
  data = raw_;
  length = rawLength_;
  return true;
}
}  // namespace room
