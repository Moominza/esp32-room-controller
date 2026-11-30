#pragma once

// Decides when to (re)connect to Wi-Fi and when to open the setup access point.
// Pure logic: the caller performs the actions. Never blocks.

#include <stdint.h>

namespace room
{
enum class WifiAction : uint8_t
{
  None,
  BeginStation,
  StartAccessPoint,
  StopAccessPoint,
  LookForBetter  // signal is weak: scan, and move only to a much stronger AP
};

struct WifiTiming
{
  uint32_t connectTimeoutMs = 20000;  // open the setup AP after this long without a link
  uint32_t retryIntervalMs = 60000;   // station retries while the AP is open
  uint32_t apCloseDelayMs = 30000;    // keep the AP this long after connecting
  uint32_t weakDelayMs = 15000;       // weak this long before looking elsewhere
  uint32_t lookIntervalMs = 60000;    // doubles after each look ...
  uint32_t maxLookIntervalMs = 1800000;  // ... up to half an hour
};

constexpr int kWeakRssi = -68;  // at or below: weak
constexpr int kGoodRssi = -64;  // at or above: good again
// A candidate must be this much stronger to be worth moving to.
constexpr int kRoamGainDb = 12;

class WifiPolicy
{
public:
  explicit WifiPolicy(WifiTiming timing = WifiTiming()) : timing_(timing) {}

  // Call regularly; returns at most one action per call. rssi 0 = unknown.
  WifiAction update(bool hasCredentials, bool linkUp, uint8_t apClients, uint32_t nowMs,
                    int rssi = 0);

  bool accessPointOpen() const { return apOpen_; }
  // Number of station attempts started since the link was last up.
  uint32_t attempts() const { return attempts_; }

private:
  WifiTiming timing_;
  uint32_t downSinceMs_ = 0;
  uint32_t upSinceMs_ = 0;
  uint32_t attemptMs_ = 0;
  uint32_t attempts_ = 0;
  bool started_ = false;
  bool wasUp_ = false;
  bool apOpen_ = false;
  bool downTooLong_ = false;
  bool weak_ = false;
  bool looked_ = false;
  uint32_t weakSinceMs_ = 0;
  uint32_t lookedMs_ = 0;
  uint32_t lookWaitMs_ = 0;

  WifiAction considerRoaming(int rssi, uint32_t nowMs);
};
}  // namespace room
