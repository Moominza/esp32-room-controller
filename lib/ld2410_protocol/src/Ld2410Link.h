#pragma once

// Receive side of the radar connection: framing, decoding, counters and the
// communication timeout. Time is passed in so it can be tested on a PC.

#include "Ld2410Parser.h"
#include "Ld2410Protocol.h"

namespace ld2410
{
enum class LinkEvent : uint8_t
{
  None,
  Measurement,
  Ack
};

class Link
{
public:
  explicit Link(uint32_t timeoutMs) : timeoutMs_(timeoutMs) {}

  // Add one received byte, then call next() until it returns None.
  void push(uint8_t byte);
  LinkEvent next(uint32_t nowMs);

  // Call regularly. Latches the offline state, so a millis() rollover cannot
  // make stale data look fresh again.
  void update(uint32_t nowMs);

  bool online() const { return online_; }
  bool everReceived() const { return validData_ > 0; }
  uint32_t ageMs(uint32_t nowMs) const { return nowMs - lastDataMs_; }
  uint32_t lastDataMs() const { return lastDataMs_; }

  // Last decoded data frame. Only meaningful while online().
  const Measurement& measurement() const { return measurement_; }
  // Valid until the next push() or next().
  const Ack& ack() const { return ack_; }

  uint32_t bytesReceived() const { return bytes_; }
  uint32_t validDataFrames() const { return validData_; }
  uint32_t validAckFrames() const { return validAcks_; }
  uint32_t invalidFrames() const { return parser_.rejectedFrames() + badPayloads_; }
  uint32_t discardedBytes() const { return parser_.discardedBytes(); }

private:
  FrameParser parser_;
  Measurement measurement_;
  Ack ack_;
  uint32_t timeoutMs_;
  uint32_t lastDataMs_ = 0;
  uint32_t bytes_ = 0;
  uint32_t validData_ = 0;
  uint32_t validAcks_ = 0;
  uint32_t badPayloads_ = 0;
  bool online_ = false;
};
}  // namespace ld2410
