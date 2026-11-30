#include "Ld2410Link.h"

namespace ld2410
{
void Link::push(uint8_t byte)
{
  bytes_++;
  parser_.push(byte);
}

LinkEvent Link::next(uint32_t nowMs)
{
  Frame frame;
  while (parser_.next(frame))
  {
    if (frame.kind == FrameKind::Data)
    {
      if (decodeMeasurement(frame.payload, frame.length, measurement_))
      {
        validData_++;
        lastDataMs_ = nowMs;
        online_ = true;
        return LinkEvent::Measurement;
      }
    }
    else if (decodeAck(frame.payload, frame.length, ack_))
    {
      validAcks_++;
      return LinkEvent::Ack;
    }
    badPayloads_++;
  }
  return LinkEvent::None;
}

void Link::update(uint32_t nowMs)
{
  if (online_ && nowMs - lastDataMs_ >= timeoutMs_)
  {
    online_ = false;
  }
}
}  // namespace ld2410
