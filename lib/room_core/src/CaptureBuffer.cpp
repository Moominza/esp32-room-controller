#include "CaptureBuffer.h"

#include <string.h>

namespace room
{
namespace
{
constexpr size_t kHeader = 5;
constexpr size_t kMaxRecord = 255;

uint32_t readMs(const uint8_t* p)
{
  return p[0] | (p[1] << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}
}  // namespace

void CaptureBuffer::attach(uint8_t* memory, size_t capacity)
{
  memory_ = memory;
  capacity_ = memory == nullptr ? 0 : capacity;
  clear();
}

void CaptureBuffer::clear()
{
  used_ = 0;
  last_ = 0;
  firstMs_ = 0;
  lastMs_ = 0;
}

bool CaptureBuffer::append(uint32_t nowMs, const uint8_t* data, size_t length)
{
  if (length == 0) return true;
  if (length > kMaxRecord) return false;

  const bool merge = used_ > 0 && nowMs - readMs(memory_ + last_) <= kMergeMs &&
                     memory_[last_ + 4] + length <= kMaxRecord;
  const size_t needed = length + (merge ? 0 : kHeader);
  if (needed > capacity_ - used_) return false;

  if (merge)
  {
    memory_[last_ + 4] = static_cast<uint8_t>(memory_[last_ + 4] + length);
  }
  else
  {
    if (used_ == 0) firstMs_ = nowMs;
    last_ = used_;
    for (int i = 0; i < 4; i++) memory_[used_ + i] = static_cast<uint8_t>(nowMs >> (8 * i));
    memory_[used_ + 4] = static_cast<uint8_t>(length);
    used_ += kHeader;
  }
  memcpy(memory_ + used_, data, length);
  used_ += length;
  lastMs_ = nowMs;
  return true;
}

bool CaptureBuffer::read(size_t& offset, uint32_t& ms, const uint8_t*& data, size_t& length) const
{
  if (offset + kHeader > used_) return false;
  ms = readMs(memory_ + offset);
  length = memory_[offset + 4];
  data = memory_ + offset + kHeader;
  offset += kHeader + length;
  return true;
}
}  // namespace room
