#pragma once

// Local dashboard and JSON API on port 80. Reads sensor data only through
// SharedState, so it is independent of the radar drivers.
//
// Status endpoints are open on the local network. Configuration endpoints need
// the "admin" login (HTTP digest) and, for changes, a custom request header
// that other web sites cannot send.

#include <Arduino.h>
#include <WebServer.h>
#include <detail/RequestHandler.h>

#include "DashboardServer.h"
#include "net/WifiManager.h"
#include "system/SharedState.h"

namespace room
{
class WebInterface
{
public:
  WebInterface(SharedState& shared, WifiManager& wifi)
      : server_(80), shared_(shared), wifi_(wifi), updateHandler_(*this)
  {
  }

  void begin();
  void update() { server_.handleClient(); }

private:
  // A dedicated handler, because WebServer::on() with an upload callback also
  // runs that callback for non-form bodies, when no upload object exists. In
  // core 2.0.17 that crashes, even for an unauthenticated request.
  class UpdateHandler : public RequestHandler
  {
  public:
    explicit UpdateHandler(WebInterface& web) : web_(web) {}
    bool canHandle(HTTPMethod method, String uri) override
    {
      return method == HTTP_POST && uri == "/api/update";
    }
    bool canUpload(String uri) override { return uri == "/api/update"; }
    bool handle(WebServer&, HTTPMethod method, String uri) override
    {
      if (!canHandle(method, uri)) return false;
      web_.handleUpdateFinished();
      return true;
    }
    void upload(WebServer&, String, HTTPUpload&) override { web_.handleUpdateData(); }

  private:
    WebInterface& web_;
  };

  DashboardServer server_;
  SharedState& shared_;
  WifiManager& wifi_;
  UpdateHandler updateHandler_;

  void securityHeaders();
  void sendAsset(const char* type, const uint8_t* start, size_t length);
  void sendJson(int code, const std::string& body);
  void sendResult(int code, const char* message);
  bool requireAdmin();
  bool requireChange();  // admin + request header

  // Firmware update over the network (adapted from the Barista Controller).
  bool updateAllowed_ = false;
  bool updateSucceeded_ = false;
  void handleUpdateData();
  void handleUpdateFinished();

  void handleStatus();
  void handleConfig();
  void handleSaveSettings();
  void handleSaveLayout();
  void handleScanResults();
  void handleWifiSave();
  void handleWifiForget();
  void handleNotFound();
};
}  // namespace room
