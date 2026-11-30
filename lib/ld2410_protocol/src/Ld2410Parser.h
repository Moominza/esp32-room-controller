#pragma once

// Byte-stream framer for LD2410 data and command-reply frames.
//
//   header (4) | payload length (2, little endian) | payload | tail (4)
//
// After a rejected candidate the parser drops one byte and rescans what it has
// buffered, so a valid frame that follows corrupted data is not lost.

#include <stddef.h>
#include <stdint.h>

namespace ld2410
{
constexpr size_t kMaxPayload = 64;
constexpr size_t kFrameOverhead = 10;  // header + length + tail

enum class FrameKind : uint8_t
{
  Data,
  Ack
};

struct Frame
{
  FrameKind kind;
  const uint8_t* payload;  // valid until the next push() or next()
  size_t length;
};

class FrameParser
{
public:
  // Add one received byte, then call next() until it returns false.
  void push(uint8_t byte);
  bool next(Frame& frame);

  uint32_t rejectedFrames() const { return rejectedFrames_; }
  uint32_t discardedBytes() const { return discardedBytes_; }
  void reset();

private:
  static constexpr size_t kCapacity = kMaxPayload + kFrameOverhead + 1;

  uint8_t buffer_[kCapacity] = {};
  size_t size_ = 0;
  size_t pendingConsume_ = 0;
  uint32_t rejectedFrames_ = 0;
  uint32_t discardedBytes_ = 0;

  void consume(size_t count);
  void releasePending();
};
}  // namespace ld2410
