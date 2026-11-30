#pragma once

// Timestamped recording of raw radar bytes in caller-provided memory.
// Record layout: time in ms (4, little endian), length (1), bytes.

#include <stddef.h>
#include <stdint.h>

namespace room
{
class CaptureBuffer
{
public:
  // Bytes arriving within this time of a record's start are added to it.
  static constexpr uint32_t kMergeMs = 5;

  void attach(uint8_t* memory, size_t capacity);
  void clear();
  // Returns false once the buffer cannot hold the data (nothing is stored).
  bool append(uint32_t nowMs, const uint8_t* data, size_t length);
  // Iterate with offset starting at 0. Returns false at the end.
  bool read(size_t& offset, uint32_t& ms, const uint8_t*& data, size_t& length) const;

  size_t used() const { return used_; }
  size_t capacity() const { return capacity_; }
  uint32_t durationMs() const { return used_ == 0 ? 0 : lastMs_ - firstMs_; }

private:
  uint8_t* memory_ = nullptr;
  size_t capacity_ = 0;
  size_t used_ = 0;
  size_t last_ = 0;  // offset of the newest record
  uint32_t firstMs_ = 0;
  uint32_t lastMs_ = 0;
};
}  // namespace room
