#include "Ld2410Parser.h"

#include <string.h>

namespace ld2410
{
namespace
{
constexpr uint8_t kDataHeader[4] = {0xF4, 0xF3, 0xF2, 0xF1};
constexpr uint8_t kDataTail[4] = {0xF8, 0xF7, 0xF6, 0xF5};
constexpr uint8_t kAckHeader[4] = {0xFD, 0xFC, 0xFB, 0xFA};
constexpr uint8_t kAckTail[4] = {0x04, 0x03, 0x02, 0x01};
}  // namespace

void FrameParser::reset()
{
  size_ = 0;
  pendingConsume_ = 0;
  rejectedFrames_ = 0;
  discardedBytes_ = 0;
}

void FrameParser::consume(size_t count)
{
  if (count >= size_)
  {
    size_ = 0;
    return;
  }
  memmove(buffer_, buffer_ + count, size_ - count);
  size_ -= count;
}

void FrameParser::releasePending()
{
  if (pendingConsume_ > 0)
  {
    consume(pendingConsume_);
    pendingConsume_ = 0;
  }
}

void FrameParser::push(uint8_t byte)
{
  releasePending();
  if (size_ == kCapacity)
  {
    // Only reachable if the caller does not drain with next().
    consume(1);
    discardedBytes_++;
  }
  buffer_[size_++] = byte;
}

bool FrameParser::next(Frame& frame)
{
  releasePending();

  while (size_ > 0)
  {
    const uint8_t* header = nullptr;
    const uint8_t* tail = nullptr;
    FrameKind kind = FrameKind::Data;

    if (buffer_[0] == kDataHeader[0])
    {
      header = kDataHeader;
      tail = kDataTail;
    }
    else if (buffer_[0] == kAckHeader[0])
    {
      header = kAckHeader;
      tail = kAckTail;
      kind = FrameKind::Ack;
    }

    const size_t headerBytes = size_ < 4 ? size_ : 4;
    if (header == nullptr || memcmp(buffer_, header, headerBytes) != 0)
    {
      consume(1);
      discardedBytes_++;
      continue;
    }

    if (size_ < 6)
    {
      return false;
    }

    const size_t length = static_cast<size_t>(buffer_[4]) | (static_cast<size_t>(buffer_[5]) << 8);
    if (length == 0 || length > kMaxPayload)
    {
      rejectedFrames_++;
      consume(1);
      discardedBytes_++;
      continue;
    }

    const size_t total = length + kFrameOverhead;
    if (size_ < total)
    {
      return false;
    }

    if (memcmp(buffer_ + 6 + length, tail, 4) != 0)
    {
      rejectedFrames_++;
      consume(1);
      discardedBytes_++;
      continue;
    }

    frame.kind = kind;
    frame.payload = buffer_ + 6;
    frame.length = length;
    pendingConsume_ = total;
    return true;
  }

  return false;
}
}  // namespace ld2410
