#pragma once

#include <Arduino.h>
#include <WebServer.h>

namespace room
{
// The core WebServer serves one connection at a time and waits up to 5 s for a
// connection that sends nothing. Browsers open such spare connections, which
// stalls the dashboard. Drop a silent connection once another one is waiting.
//
// Relies on protected members of WebServer in Arduino ESP32 2.0.17.
class DashboardServer : public WebServer
{
public:
  using WebServer::WebServer;

  void handleClient() override
  {
    if (_currentStatus == HC_WAIT_READ && millis() - _statusChange >= kSilentLimitMs &&
        !_currentClient.available() && _server.hasClient())
    {
      _currentClient.stop();
      _currentStatus = HC_NONE;
    }
    WebServer::handleClient();
  }

private:
  static constexpr uint32_t kSilentLimitMs = 300;
};
}  // namespace room
