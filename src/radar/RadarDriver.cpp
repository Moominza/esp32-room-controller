#include "RadarDriver.h"

#include "BoardConfig.h"

namespace room
{
namespace
{
// Upper bound per update() so a busy UART cannot starve the rest of the loop.
constexpr int kMaxBytesPerUpdate = 512;
}  // namespace

RadarDriver::RadarDriver()
    : uart_(board::kRadarUartNumber),
      link_(board::kRadarTimeoutMs),
      session_(&RadarDriver::writeToUart, this)
{
}

void RadarDriver::begin(uint32_t nowMs)
{
  if (board::kRadarOutPin >= 0)
  {
    pinMode(board::kRadarOutPin, INPUT_PULLDOWN);
  }
  uart_.setRxBufferSize(board::kRadarRxBufferBytes);
  uart_.begin(board::kRadarBaud, SERIAL_8N1, board::kRadarRxPin, board::kRadarTxPin);
  link_.update(nowMs);
}

void RadarDriver::update(uint32_t nowMs)
{
  for (int i = 0; i < kMaxBytesPerUpdate && uart_.available() > 0; i++)
  {
    const uint8_t byte = static_cast<uint8_t>(uart_.read());
    if (rawActive_ && rawLength_ < kRawCapacity)
    {
      raw_[rawLength_++] = byte;
    }
    link_.push(byte);
    ld2410::LinkEvent event;
    while ((event = link_.next(nowMs)) != ld2410::LinkEvent::None)
    {
      if (event == ld2410::LinkEvent::Ack)
      {
        session_.onAck(link_.ack(), nowMs);
      }
    }
  }
  link_.update(nowMs);
  session_.update(nowMs);
}

bool RadarDriver::requestInfo(uint32_t nowMs)
{
  const ld2410::Operation operations[] = {ld2410::Operation::ReadFirmware,
                                          ld2410::Operation::ReadParameters,
                                          ld2410::Operation::ReadResolution};
  return session_.start(operations, 3, nowMs);
}

bool RadarDriver::setEngineeringMode(bool enabled, uint32_t nowMs)
{
  const ld2410::Operation operation =
      enabled ? ld2410::Operation::EngineeringOn : ld2410::Operation::EngineeringOff;
  return session_.start(&operation, 1, nowMs);
}

void RadarDriver::startRawCapture(uint32_t nowMs)
{
  rawLength_ = 0;
  rawStartMs_ = nowMs;
  rawActive_ = true;
}

bool RadarDriver::takeRawCapture(uint32_t nowMs, const uint8_t*& data, size_t& length)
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

int RadarDriver::outPinLevel() const
{
  return board::kRadarOutPin >= 0 ? digitalRead(board::kRadarOutPin) : -1;
}

void RadarDriver::writeToUart(const uint8_t* data, size_t length, void* context)
{
  static_cast<RadarDriver*>(context)->uart_.write(data, length);
}
}  // namespace room
