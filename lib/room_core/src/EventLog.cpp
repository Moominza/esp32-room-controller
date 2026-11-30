#include "EventLog.h"

#include <string.h>

namespace room
{
void EventLog::add(uint32_t uptimeMs, const char* text)
{
  Entry& entry = entries_[next_];
  entry.uptimeMs = uptimeMs;
  strncpy(entry.text, text == nullptr ? "" : text, kTextSize - 1);
  entry.text[kTextSize - 1] = '\0';
  next_ = (next_ + 1) % kCapacity;
  if (count_ < kCapacity) count_++;
}

const EventLog::Entry& EventLog::at(size_t index) const
{
  const size_t oldest = count_ < kCapacity ? 0 : next_;
  return entries_[(oldest + index) % kCapacity];
}
}  // namespace room
