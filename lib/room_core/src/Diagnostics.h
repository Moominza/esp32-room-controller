#pragma once

// Bounded runtime measurements for finding communication faults. Portable.

#include <stddef.h>
#include <stdint.h>

#include <string>

namespace room
{
// Running minimum, maximum, latest and average of a measurement.
struct Stat
{
  uint32_t count = 0;
  uint32_t last = 0;
  uint32_t min = 0;
  uint32_t max = 0;
  uint64_t sum = 0;

  void add(uint32_t value);
  uint32_t average() const { return count == 0 ? 0 : static_cast<uint32_t>(sum / count); }
};

// Newest N samples, oldest first.
template <typename T, size_t N>
class History
{
public:
  static constexpr size_t kCapacity = N;

  void add(const T& value)
  {
    items_[next_] = value;
    next_ = (next_ + 1) % N;
    if (count_ < N) count_++;
  }
  size_t size() const { return count_; }
  const T& at(size_t index) const { return items_[(count_ < N ? index : next_ + index) % N]; }

private:
  T items_[N] = {};
  size_t next_ = 0;
  size_t count_ = 0;
};

struct SignalSample
{
  uint32_t uptimeS;
  int8_t rssi;  // 0 = not connected
};

struct DisconnectSample
{
  uint32_t uptimeS;
  uint8_t reason;
};

// Measured by the network task.
struct NetworkDiagnostics
{
  Stat requestMs;     // time the server spent on a request, including sending
  Stat connectionMs;  // from accepting a connection to the reply being sent
  uint32_t requests = 0;
  uint32_t slowRequests = 0;     // 1 s or more from accept to reply
  uint32_t sendFailures = 0;     // reply abandoned because the client stopped taking data
  uint32_t silentDropped = 0;    // idle connections dropped for a waiting one
  uint32_t disconnects = 0;      // Wi-Fi station disconnect events
  uint32_t reconnects = 0;
  uint8_t channel = 0;
  char bssid[18] = "";
  bool lockedToBssid = false;
  bool powerSave = false;        // as reported by the Wi-Fi driver
  History<SignalSample, 180> signal;  // one every 10 s: 30 minutes
  History<DisconnectSample, 12> reasons;
};

// Measured by the sensing loop.
struct SensingDiagnostics
{
  Stat loopGapUs;  // time between successive reads of the radar UART
  uint32_t maxBacklogBytes = 0;
  uint32_t uartOverflows = 0;  // hardware FIFO or driver buffer overflow
  uint32_t uartErrors = 0;     // framing, parity and break errors
  uint32_t sensorTimeouts = 0;           // radar went offline unprompted
  uint32_t sensorPausesForCommands = 0;  // offline during a command session
};

struct SystemDiagnostics
{
  uint32_t uptimeS = 0;
  const char* resetReason = "";
  uint32_t freeHeap = 0;
  uint32_t minFreeHeap = 0;
  uint32_t largestBlock = 0;
  uint32_t minLargestBlock = 0;
  uint32_t loopStackFree = 0;  // lowest ever, bytes
  uint32_t loopStackSize = 0;
  uint32_t netStackFree = 0;
  uint32_t netStackSize = 0;
  uint32_t maxLockWaitUs = 0;  // longest wait for the shared-state mutex
  uint32_t validFrames = 0;
  uint32_t invalidFrames = 0;
  uint32_t uartBytes = 0;
};

// Common Wi-Fi disconnect reason codes of ESP-IDF.
const char* wifiReasonText(uint8_t reason);
std::string diagnosticsJson(const SystemDiagnostics& system, const NetworkDiagnostics& network,
                            const SensingDiagnostics& sensing);
}  // namespace room
