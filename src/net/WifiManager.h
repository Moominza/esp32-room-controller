#pragma once

// Non-blocking Wi-Fi station, setup access point, captive DNS, mDNS and scan.
// Adapted from the Barista Controller's WifiOta module. All methods must be
// called from the network task.

#include <Arduino.h>
#include <DNSServer.h>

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
  bool wasConnected_ = false;
  bool everConnected_ = false;
  bool apActive_ = false;
  bool mdnsStarted_ = false;

  void beginStation();
  void startAccessPoint();
  void stopAccessPoint();
  void publish(bool connected);
};
}  // namespace room
