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
  StopAccessPoint
};

struct WifiTiming
{
  uint32_t connectTimeoutMs = 20000;  // open the setup AP after this long without a link
  uint32_t retryIntervalMs = 60000;   // station retries while the AP is open
  uint32_t apCloseDelayMs = 30000;    // keep the AP this long after connecting
};

class WifiPolicy
{
public:
  explicit WifiPolicy(WifiTiming timing = WifiTiming()) : timing_(timing) {}

  // Call regularly; returns at most one action per call.
  WifiAction update(bool hasCredentials, bool linkUp, uint8_t apClients, uint32_t nowMs);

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
};
}  // namespace room
