#pragma once

// Fixed-size ring of recent events (adapted from the Barista event log).

#include <stddef.h>
#include <stdint.h>

namespace room
{
class EventLog
{
public:
  static constexpr size_t kCapacity = 60;
  static constexpr size_t kTextSize = 80;

  struct Entry
  {
    uint32_t uptimeMs = 0;
    char text[kTextSize] = "";
  };

  void add(uint32_t uptimeMs, const char* text);
  size_t size() const { return count_; }
  // 0 = oldest.
  const Entry& at(size_t index) const;

private:
  Entry entries_[kCapacity];
  size_t next_ = 0;
  size_t count_ = 0;
};
}  // namespace room
