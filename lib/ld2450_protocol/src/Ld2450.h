#pragma once

// HLK-LD2450 periodic tracking frames. No Arduino dependency.
//
//   AA FF 03 00 | 3 x { x(2), y(2), speed(2), resolution(2) } | 55 CC
//
// x, y and speed are sign-magnitude, little endian: bit 15 set means positive.
// Command and reply frames use the same format as the LD2410 family and are
// handled by the ld2410 library.

#include <stddef.h>
#include <stdint.h>

namespace ld2450
{
constexpr uint8_t kMaxTargets = 3;
constexpr size_t kFrameSize = 30;
constexpr size_t kSlotSize = 8;

struct Target
{
  bool present = false;
  int16_t xMm = 0;       // lateral, relative to the sensor
  int16_t yMm = 0;       // away from the sensor
  int16_t speedCmS = 0;  // radial speed; positive = moving away
  uint16_t resolutionMm = 0;
};

struct Frame
{
  Target targets[kMaxTargets];
  uint8_t raw[kMaxTargets][kSlotSize] = {};  // the three slots as received

  // True if any byte of the slot is non-zero, whether or not it is a target.
  bool slotOccupied(uint8_t slot) const;

  uint8_t targetCount() const;
  bool anyMoving() const;      // a target with non-zero speed
  bool anyStationary() const;  // a target with zero speed
};

// data must hold kFrameSize bytes. Returns false if header or tail are wrong.
bool decodeFrame(const uint8_t* data, Frame& out);

uint16_t distanceMm(const Target& target);
// Degrees from the sensor's forward axis, positive towards +x.
float angleDegrees(const Target& target);

// Resynchronising framer, counters and communication timeout.
class Link
{
public:
  explicit Link(uint32_t timeoutMs) : timeoutMs_(timeoutMs) {}

  // Returns true when this byte completed a valid frame.
  bool push(uint8_t byte, uint32_t nowMs);
  // Call regularly. Latches the offline state across millis() rollover.
  void update(uint32_t nowMs);

  bool online() const { return online_; }
  bool everReceived() const { return validFrames_ > 0; }
  uint32_t lastFrameMs() const { return lastFrameMs_; }
  // Only meaningful while online().
  const Frame& frame() const { return frame_; }

  uint32_t bytesReceived() const { return bytes_; }
  uint32_t validFrames() const { return validFrames_; }
  uint32_t invalidFrames() const { return invalidFrames_; }
  // Valid frames that carried 0, 1, 2 or 3 targets, since the last reset.
  uint32_t framesWithTargets(uint8_t count) const
  {
    return count <= kMaxTargets ? byCount_[count] : 0;
  }
  void resetTargetCounts();

private:
  uint8_t buffer_[kFrameSize] = {};
  size_t size_ = 0;
  Frame frame_;
  uint32_t timeoutMs_;
  uint32_t lastFrameMs_ = 0;
  uint32_t bytes_ = 0;
  uint32_t validFrames_ = 0;
  uint32_t invalidFrames_ = 0;
  uint32_t byCount_[kMaxTargets + 1] = {};
  bool online_ = false;

  void resynchronise();
};
}  // namespace ld2450
