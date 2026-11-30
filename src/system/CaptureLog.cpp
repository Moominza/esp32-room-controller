#include "CaptureLog.h"

namespace room
{
namespace
{
// About 90 seconds of LD2450 data; the smaller size is a fallback.
constexpr size_t kSizes[] = {64 * 1024, 32 * 1024};
}  // namespace

bool CaptureLog::start()
{
  xSemaphoreTake(mutex_, portMAX_DELAY);
  recording_ = false;
  if (memory_ == nullptr)
  {
    for (size_t size : kSizes)
    {
      memory_ = static_cast<uint8_t*>(malloc(size));
      if (memory_ != nullptr)
      {
        memorySize_ = size;
        break;
      }
    }
  }
  buffer_.attach(memory_, memorySize_);
  full_ = false;
  recording_ = memory_ != nullptr;
  xSemaphoreGive(mutex_);
  return memory_ != nullptr;
}

void CaptureLog::stop()
{
  xSemaphoreTake(mutex_, portMAX_DELAY);
  recording_ = false;
  xSemaphoreGive(mutex_);
}

void CaptureLog::append(uint32_t nowMs, const uint8_t* data, size_t length)
{
  if (!recording_) return;
  xSemaphoreTake(mutex_, portMAX_DELAY);
  if (recording_ && !buffer_.append(nowMs, data, length))
  {
    recording_ = false;
    full_ = true;
  }
  xSemaphoreGive(mutex_);
}
}  // namespace room
