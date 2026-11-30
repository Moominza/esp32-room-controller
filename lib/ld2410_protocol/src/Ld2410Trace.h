#pragma once

// Byte-level record of one configuration session: every command sent and
// everything received between commands, independent of any frame parsing.

#include <stddef.h>
#include <stdint.h>

namespace ld2410
{
constexpr size_t kTraceEntries = 16;
constexpr size_t kTraceBytes = 96;

struct TraceEntry
{
  uint32_t ms = 0;  // time of the first byte
  bool transmit = false;
  bool truncated = false;
  uint8_t length = 0;
  uint8_t data[kTraceBytes] = {};
};

class Trace
{
public:
  void clear() { size_ = 0; }
  void transmit(uint32_t nowMs, const uint8_t* data, size_t length);
  // Consecutive received bytes share one entry.
  void receive(uint32_t nowMs, uint8_t byte);

  size_t size() const { return size_; }
  const TraceEntry& at(size_t index) const { return entries_[index]; }

private:
  TraceEntry entries_[kTraceEntries];
  size_t size_ = 0;

  TraceEntry* add(uint32_t nowMs, bool transmit);
  static void append(TraceEntry& entry, uint8_t byte);
};
}  // namespace ld2410
