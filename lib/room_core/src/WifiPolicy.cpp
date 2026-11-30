#include "WifiPolicy.h"

namespace room
{
WifiAction WifiPolicy::considerRoaming(int rssi, uint32_t nowMs)
{
  if (rssi >= kGoodRssi && rssi < 0)
  {
    weak_ = false;
    looked_ = false;  // a later weak spell starts with the short interval
    return WifiAction::None;
  }
  if (rssi >= 0 || rssi > kWeakRssi) return WifiAction::None;
  if (!weak_)
  {
    weak_ = true;
    weakSinceMs_ = nowMs;
  }
  if (nowMs - weakSinceMs_ < timing_.weakDelayMs) return WifiAction::None;
  if (looked_ && nowMs - lookedMs_ < lookWaitMs_) return WifiAction::None;

  lookWaitMs_ = !looked_ ? timing_.lookIntervalMs
                : lookWaitMs_ >= timing_.maxLookIntervalMs / 2 ? timing_.maxLookIntervalMs
                                                               : lookWaitMs_ * 2;
  looked_ = true;
  lookedMs_ = nowMs;
  return WifiAction::LookForBetter;
}

WifiAction WifiPolicy::update(bool hasCredentials, bool linkUp, uint8_t apClients, uint32_t nowMs,
                              int rssi)
{
  if (!started_)
  {
    started_ = true;
    downSinceMs_ = nowMs;
  }

  if (!hasCredentials)
  {
    if (!apOpen_)
    {
      apOpen_ = true;
      return WifiAction::StartAccessPoint;
    }
    return WifiAction::None;
  }

  if (linkUp)
  {
    if (!wasUp_)
    {
      wasUp_ = true;
      upSinceMs_ = nowMs;
      attempts_ = 0;
      downTooLong_ = false;
    }
    if (apOpen_ && nowMs - upSinceMs_ >= timing_.apCloseDelayMs)
    {
      apOpen_ = false;
      return WifiAction::StopAccessPoint;
    }
    return apOpen_ ? WifiAction::None : considerRoaming(rssi, nowMs);
  }

  weak_ = false;
  if (wasUp_)
  {
    // Link just dropped. The Wi-Fi stack reconnects by itself first.
    wasUp_ = false;
    downSinceMs_ = nowMs;
    attemptMs_ = nowMs;
    attempts_ = 1;
    return WifiAction::None;
  }

  if (attempts_ == 0)
  {
    attempts_ = 1;
    attemptMs_ = nowMs;
    return WifiAction::BeginStation;
  }

  // Latched so that millis() rollover cannot reset the outage duration.
  downTooLong_ = downTooLong_ || nowMs - downSinceMs_ >= timing_.connectTimeoutMs;
  if (!apOpen_ && downTooLong_)
  {
    apOpen_ = true;
    attemptMs_ = nowMs;
    return WifiAction::StartAccessPoint;
  }

  const uint32_t interval = apOpen_ ? timing_.retryIntervalMs : timing_.connectTimeoutMs;
  // Retrying hops radio channels, so leave a connected AP client undisturbed.
  if (nowMs - attemptMs_ >= interval && !(apOpen_ && apClients > 0))
  {
    attempts_++;
    attemptMs_ = nowMs;
    return WifiAction::BeginStation;
  }
  return WifiAction::None;
}
}  // namespace room
