#pragma once

// Non-blocking Wi-Fi station, setup access point, captive DNS, mDNS and scan.
// Adapted from the Barista Controller's WifiOta module. All methods must be
// called from the network task.

#include <Arduino.h>
#include <DNSServer.h>

#include <atomic>

#include "Diagnostics.h"
#include "WifiPolicy.h"
#include "system/SharedState.h"

namespace room
{
class WifiManager
{
public:
  explicit WifiManager(SharedState& shared) : shared_(shared) {}

  void begin();
  void update(uint32_t nowMs);

  const char* setupKey() const { return key_; }
  const WifiCredentials& credentials() const { return credentials_; }

  void startScan();
  // True while the hotspot is open and no stored network has ever worked
  // (first-time setup, or a mistyped password).
  bool openSetup() const
  {
    return apActive_ && (!credentials_.present() || !credentials_.verified);
  }
  // Wi-Fi fields of the diagnostics; the web server fills the rest.
  NetworkDiagnostics& diagnostics() { return diagnostics_; }
  // For comparison tests only; not stored. Power saving is off by default.
  void setPowerSave(bool enabled);

private:
  SharedState& shared_;
  WifiPolicy policy_;
  DNSServer dns_;
  WifiCredentials credentials_;
  char key_[kSetupKeySize] = "";
  char hostname_[16] = "";
  char apSsid_[16] = "";
  uint32_t lastPublishMs_ = 0;
  uint32_t reconnects_ = 0;
  NetworkDiagnostics diagnostics_;
  uint32_t lastSignalMs_ = 0;
  // Written by the Wi-Fi event task.
  std::atomic<uint32_t> disconnectEvents_{0};
  std::atomic<uint8_t> disconnectReason_{0};
  uint32_t reportedDisconnects_ = 0;
  bool wasConnected_ = false;
  bool everConnected_ = false;
  bool apActive_ = false;
  bool mdnsStarted_ = false;
  bool roamScan_ = false;

  void beginStation();
  void finishRoamScan();
  void startAccessPoint();
  void stopAccessPoint();
  void publish(bool connected);
  void measure(bool connected, uint32_t nowMs);
};
}  // namespace room
