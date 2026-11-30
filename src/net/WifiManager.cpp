#include "WifiManager.h"

#include <ESPmDNS.h>
#include <WiFi.h>

#include "SettingsValidation.h"

namespace room
{
namespace
{
constexpr uint32_t kPublishIntervalMs = 500;
constexpr uint8_t kDnsPort = 53;
}  // namespace

void WifiManager::begin()
{
  settings::loadWifi(credentials_);

  const uint64_t mac = ESP.getEfuseMac();
  const uint8_t* b = reinterpret_cast<const uint8_t*>(&mac);
  snprintf(hostname_, sizeof(hostname_), "room-%02x%02x", b[4], b[5]);
  snprintf(apSsid_, sizeof(apSsid_), "RoomCtl-%02X%02X", b[4], b[5]);

  WiFi.persistent(false);
  WiFi.setHostname(hostname_);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  settings::ensureSetupKey(key_);
  publish(false);
}

void WifiManager::update(uint32_t nowMs)
{
  const bool connected = WiFi.status() == WL_CONNECTED;
  const uint8_t apClients = apActive_ ? WiFi.softAPgetStationNum() : 0;

  switch (policy_.update(credentials_.present(), connected, apClients, nowMs))
  {
    case WifiAction::BeginStation: beginStation(); break;
    case WifiAction::StartAccessPoint: startAccessPoint(); break;
    case WifiAction::StopAccessPoint: stopAccessPoint(); break;
    case WifiAction::None: break;
  }

  if (connected != wasConnected_)
  {
    wasConnected_ = connected;
    if (connected)
    {
      if (everConnected_) reconnects_++;
      everConnected_ = true;
      WiFi.setAutoReconnect(true);
      if (!mdnsStarted_ && MDNS.begin(hostname_))
      {
        MDNS.addService("http", "tcp", 80);
        mdnsStarted_ = true;
      }
      char text[EventLog::kTextSize];
      snprintf(text, sizeof(text), "Wi-Fi connected: http://%s/ (%s.local)",
               WiFi.localIP().toString().c_str(), hostname_);
      shared_.log(text);
    }
    else
    {
      shared_.log("Wi-Fi connection lost");
    }
    publish(connected);
  }

  if (apActive_)
  {
    dns_.processNextRequest();
  }

  if (nowMs - lastPublishMs_ >= kPublishIntervalMs)
  {
    lastPublishMs_ = nowMs;
    publish(connected);
  }
}

void WifiManager::beginStation()
{
  uint8_t bssid[6];
  // Alternate with an unlocked attempt in case the locked access point is gone.
  const bool lock = credentials_.useBssid && policy_.attempts() % 2 == 1 &&
                    parseBssid(credentials_.bssid, bssid);
  Serial.printf("[wifi] connecting (attempt %lu%s)\n",
                static_cast<unsigned long>(policy_.attempts()), lock ? ", locked to BSSID" : "");
  WiFi.disconnect(false, false);
  if (lock)
  {
    WiFi.begin(credentials_.ssid, credentials_.password, credentials_.channel, bssid);
  }
  else
  {
    WiFi.begin(credentials_.ssid, credentials_.password);
  }
}

void WifiManager::startAccessPoint()
{
  // Background reconnection hops channels and disturbs access point clients.
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false);
  WiFi.mode(WIFI_AP_STA);
  const IPAddress ip(192, 168, 4, 1);
  WiFi.softAPConfig(ip, ip, IPAddress(255, 255, 255, 0));
  apActive_ = WiFi.softAP(apSsid_, key_);
  if (!apActive_)
  {
    shared_.log("Setup access point failed to start");
    return;
  }
  dns_.start(kDnsPort, "*", ip);
  shared_.log("Setup access point open");
  // Shown only while commissioning, to whoever has the USB cable.
  Serial.printf("[wifi] join \"%s\" with setup key %s, then open http://192.168.4.1/\n", apSsid_,
                key_);
}

void WifiManager::stopAccessPoint()
{
  dns_.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apActive_ = false;
  shared_.log("Setup access point closed");
}

void WifiManager::startScan()
{
  if (WiFi.scanComplete() == WIFI_SCAN_RUNNING) return;
  // A station that is still trying to connect makes scans fail.
  if (WiFi.status() != WL_CONNECTED) WiFi.disconnect(false, false);
  WiFi.scanDelete();
  WiFi.scanNetworks(true, false);
}

void WifiManager::publish(bool connected)
{
  NetworkStatus status;
  strlcpy(status.mode,
          connected                  ? "connected"
          : apActive_                ? "setup_ap"
          : credentials_.present()   ? "connecting"
                                     : "starting",
          sizeof(status.mode));
  status.connected = connected;
  status.apOpen = apActive_;
  status.hasCredentials = credentials_.present();
  strlcpy(status.ssid, credentials_.ssid, sizeof(status.ssid));
  strlcpy(status.hostname, hostname_, sizeof(status.hostname));
  strlcpy(status.apSsid, apSsid_, sizeof(status.apSsid));
  if (connected)
  {
    strlcpy(status.ip, WiFi.localIP().toString().c_str(), sizeof(status.ip));
    status.rssi = WiFi.RSSI();
  }
  if (apActive_)
  {
    strlcpy(status.apIp, WiFi.softAPIP().toString().c_str(), sizeof(status.apIp));
    status.apClients = WiFi.softAPgetStationNum();
  }
  status.reconnects = reconnects_;
  shared_.publishNetwork(status);
}
}  // namespace room
