#include "RadarManager.h"

#include "BoardConfig.h"

namespace room
{
namespace
{
// Upper bound per update() so a busy UART cannot starve the rest of the loop.
constexpr int kMaxBytesPerUpdate = 512;
constexpr size_t kCaptureChunk = 64;
}  // namespace

RadarManager::RadarManager(CaptureLog& capture)
    : capture_(capture),
      uart_(board::kRadarUartNumber),
      ld2410_(uart_),
      ld2450_(uart_),
      active_(&ld2450_)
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
  uart_.onReceiveError([this](hardwareSerial_error_t error) {
    if (error == UART_BUFFER_FULL_ERROR || error == UART_FIFO_OVF_ERROR)
    {
      uartOverflows_ = uartOverflows_ + 1;
    }
    else
    {
      uartErrors_ = uartErrors_ + 1;
    }
  });
}

size_t RadarManager::update(uint32_t nowMs)
{
  const size_t waiting = static_cast<size_t>(uart_.available());
  uint8_t chunk[kCaptureChunk];
  size_t chunkLength = 0;
  for (int i = 0; i < kMaxBytesPerUpdate && uart_.available() > 0; i++)
  {
    const uint8_t byte = static_cast<uint8_t>(uart_.read());
    if (rawActive_ && rawLength_ < kRawCapacity)
    {
      raw_[rawLength_++] = byte;
    }
    chunk[chunkLength++] = byte;
    if (chunkLength == sizeof(chunk))
    {
      capture_.append(nowMs, chunk, chunkLength);
      chunkLength = 0;
    }
    active_->receive(byte, nowMs);
  }
  capture_.append(nowMs, chunk, chunkLength);
  active_->update(nowMs);
  return waiting;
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
