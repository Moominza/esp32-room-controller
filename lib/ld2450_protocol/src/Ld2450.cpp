#include "Ld2450.h"

#include <math.h>
#include <string.h>

namespace ld2450
{
namespace
{
constexpr uint8_t kHeader[4] = {0xAA, 0xFF, 0x03, 0x00};
constexpr uint8_t kTail[2] = {0x55, 0xCC};

int16_t signMagnitude(const uint8_t* p)
{
  const int16_t magnitude = static_cast<int16_t>(((p[1] & 0x7F) << 8) | p[0]);
  return (p[1] & 0x80) ? magnitude : static_cast<int16_t>(-magnitude);
}
}  // namespace

bool Frame::slotOccupied(uint8_t slot) const
{
  if (slot >= kMaxTargets) return false;
  for (uint8_t byte : raw[slot])
  {
    if (byte != 0) return true;
  }
  return false;
}

uint8_t Frame::targetCount() const
{
  uint8_t count = 0;
  for (const Target& target : targets)
  {
    count += target.present ? 1 : 0;
  }
  return count;
}

bool Frame::anyMoving() const
{
  for (const Target& target : targets)
  {
    if (target.present && target.speedCmS != 0) return true;
  }
  return false;
}

bool Frame::anyStationary() const
{
  for (const Target& target : targets)
  {
    if (target.present && target.speedCmS == 0) return true;
  }
  return false;
}

bool decodeFrame(const uint8_t* data, Frame& out)
{
  if (data == nullptr || memcmp(data, kHeader, 4) != 0 ||
      memcmp(data + kFrameSize - 2, kTail, 2) != 0)
  {
    return false;
  }
  Frame frame;
  for (uint8_t i = 0; i < kMaxTargets; i++)
  {
    const uint8_t* p = data + 4 + i * kSlotSize;
    memcpy(frame.raw[i], p, kSlotSize);
    Target& target = frame.targets[i];
    target.xMm = signMagnitude(p);
    target.yMm = signMagnitude(p + 2);
    // An unused slot is all zero; a real target cannot sit on the sensor.
    target.present = target.xMm != 0 || target.yMm != 0;
    if (target.present)
    {
      target.speedCmS = signMagnitude(p + 4);
      target.resolutionMm = static_cast<uint16_t>(p[6] | (p[7] << 8));
    }
  }
  out = frame;
  return true;
}

uint16_t distanceMm(const Target& target)
{
  const float x = target.xMm;
  const float y = target.yMm;
  return static_cast<uint16_t>(lroundf(sqrtf(x * x + y * y)));
}

float angleDegrees(const Target& target)
{
  return atan2f(target.xMm, target.yMm) * 57.2957795f;
}

// Drop bytes until the buffer starts with a (partial) header.
void Link::resynchronise()
{
  while (size_ > 0)
  {
    const size_t n = size_ < 4 ? size_ : 4;
    if (memcmp(buffer_, kHeader, n) == 0)
    {
      return;
    }
    size_--;
    memmove(buffer_, buffer_ + 1, size_);
  }
}

bool Link::push(uint8_t byte, uint32_t nowMs)
{
  bytes_++;
  buffer_[size_++] = byte;
  resynchronise();
  if (size_ < kFrameSize)
  {
    return false;
  }

  if (decodeFrame(buffer_, frame_))
  {
    size_ = 0;
    validFrames_++;
    byCount_[frame_.targetCount()]++;
    lastFrameMs_ = nowMs;
    online_ = true;
    return true;
  }

  invalidFrames_++;
  size_--;
  memmove(buffer_, buffer_ + 1, size_);
  resynchronise();
  return false;
}

void Link::resetTargetCounts()
{
  for (uint32_t& count : byCount_) count = 0;
}

void Link::update(uint32_t nowMs)
{
  if (online_ && nowMs - lastFrameMs_ >= timeoutMs_)
  {
    online_ = false;
  }
}
}  // namespace ld2450
