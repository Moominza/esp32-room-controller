#include "Ld2410Trace.h"

namespace ld2410
{
// Returns nullptr when full: the start of a session matters most.
TraceEntry* Trace::add(uint32_t nowMs, bool transmit)
{
  if (size_ == kTraceEntries) return nullptr;
  TraceEntry& entry = entries_[size_++];
  entry.ms = nowMs;
  entry.transmit = transmit;
  entry.truncated = false;
  entry.length = 0;
  return &entry;
}

void Trace::append(TraceEntry& entry, uint8_t byte)
{
  if (entry.length == kTraceBytes)
  {
    entry.truncated = true;
    return;
  }
  entry.data[entry.length++] = byte;
}

void Trace::transmit(uint32_t nowMs, const uint8_t* data, size_t length)
{
  TraceEntry* entry = add(nowMs, true);
  if (entry == nullptr) return;
  for (size_t i = 0; i < length; i++) append(*entry, data[i]);
}

void Trace::receive(uint32_t nowMs, uint8_t byte)
{
  TraceEntry* entry = size_ > 0 && !entries_[size_ - 1].transmit ? &entries_[size_ - 1]
                                                                 : add(nowMs, false);
  if (entry != nullptr) append(*entry, byte);
}
}  // namespace ld2410
