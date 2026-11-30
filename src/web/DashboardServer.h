#pragma once

#include <Arduino.h>
#include <WebServer.h>
#include <lwip/sockets.h>

namespace room
{
// The core WebServer serves one connection at a time. Two of its behaviours let
// one client stall everyone, which matters on a weak Wi-Fi link:
//  - it waits up to 5 s for a connection that sends nothing (browsers open
//    spare ones);
//  - a write can block for 10 s or more and then returns a partial count that
//    the server ignores, so the reply continues with a hole in it.
// This subclass drops silent connections when another is waiting, and closes the
// connection when a reply stalls, so the client sees a failure instead of a
// damaged reply. A slow but advancing transfer is allowed to finish.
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
      silentDropped_++;
    }
    WebServer::handleClient();
  }

  // Milliseconds since the connection being served was accepted.
  uint32_t connectionAgeMs() const { return millis() - _statusChange; }
  uint32_t silentDropped() const { return silentDropped_; }
  uint32_t sendFailures() const { return sendFailures_; }

protected:
  size_t _currentClientWrite(const char* data, size_t length) override
  {
    return writeBounded(reinterpret_cast<const uint8_t*>(data), length);
  }
  size_t _currentClientWrite_P(PGM_P data, size_t length) override
  {
    return writeBounded(reinterpret_cast<const uint8_t*>(data), length);
  }

private:
  // Generous enough for a real request delayed by a weak Wi-Fi link.
  static constexpr uint32_t kSilentLimitMs = 1000;
  static constexpr uint32_t kStallLimitMs = 5000;   // no progress at all
  static constexpr uint32_t kReplyLimitMs = 30000;  // one write, however slow

  uint32_t silentDropped_ = 0;
  uint32_t sendFailures_ = 0;

  size_t writeBounded(const uint8_t* data, size_t length)
  {
    const int socket = _currentClient.fd();
    if (socket < 0) return 0;  // already abandoned
    const uint32_t started = millis();
    uint32_t progressed = started;
    size_t sent = 0;
    while (sent < length)
    {
      // lwip_send: plain send() would resolve to WebServer::send.
      const int result = lwip_send(socket, data + sent, length - sent, MSG_DONTWAIT);
      const uint32_t now = millis();
      if (result > 0)
      {
        sent += result;
        progressed = now;
      }
      else if (result < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
      {
        break;
      }
      else if (now - progressed >= kStallLimitMs)
      {
        break;
      }
      else
      {
        delay(2);
      }
      if (now - started >= kReplyLimitMs && sent < length) break;
    }
    if (sent < length)
    {
      sendFailures_++;
      _currentClient.stop();
    }
    return sent;
  }
};
}  // namespace room
