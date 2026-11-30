#include "WifiManager.h"

#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include "BoardConfig.h"
#include "SettingsValidation.h"

namespace room
{
namespace
{
constexpr uint32_t kPublishIntervalMs = 500;
constexpr uint32_t kSignalIntervalMs = 10000;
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
  // Several access points may share one name. By default the first one found is
  // joined, which can be the weakest; search all channels and take the strongest.
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.setAutoReconnect(true);
  WiFi.onEvent(
      [this](arduino_event_id_t, arduino_event_info_t info) {
        disconnectReason_ = info.wifi_sta_disconnected.reason;
        disconnectEvents_++;
      },
      ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  settings::ensureSetupKey(key_);
  publish(false);
}

void WifiManager::update(uint32_t nowMs)
{
  const bool connected = WiFi.status() == WL_CONNECTED;
  const uint8_t apClients = apActive_ ? WiFi.softAPgetStationNum() : 0;

  const int rssi = connected ? WiFi.RSSI() : 0;
  switch (policy_.update(credentials_.present(), connected, apClients, nowMs, rssi))
  {
    case WifiAction::BeginStation: beginStation(); break;
    case WifiAction::StartAccessPoint: startAccessPoint(); break;
    case WifiAction::StopAccessPoint: stopAccessPoint(); break;
    case WifiAction::LookForBetter:
      // Respect the user's choice of one access point.
      if (!credentials_.useBssid && WiFi.scanComplete() != WIFI_SCAN_RUNNING)
      {
        WiFi.scanDelete();
        roamScan_ = WiFi.scanNetworks(true, false) == WIFI_SCAN_RUNNING;
      }
      break;
    case WifiAction::None: break;
  }

  if (connected != wasConnected_)
  {
    wasConnected_ = connected;
    if (connected)
    {
      if (everConnected_) reconnects_++;
      everConnected_ = true;
      if (!credentials_.verified)
      {
        credentials_.verified = true;
        settings::markWifiVerified();
      }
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
  if (roamScan_) finishRoamScan();
  measure(connected, nowMs);

  if (nowMs - lastPublishMs_ >= kPublishIntervalMs)
  {
    lastPublishMs_ = nowMs;
    publish(connected);
  }
}

void WifiManager::measure(bool connected, uint32_t nowMs)
{
  const uint32_t events = disconnectEvents_;
  if (events != reportedDisconnects_)
  {
    reportedDisconnects_ = events;
    const uint8_t reason = disconnectReason_;
    diagnostics_.disconnects = events;
    diagnostics_.reasons.add({nowMs / 1000, reason});
    // Our own disconnect() before a new attempt reports "left the network".
    if (reason != 8)
    {
      char text[EventLog::kTextSize];
      snprintf(text, sizeof(text), "Wi-Fi disconnect, reason %u (%s)", reason,
               wifiReasonText(reason));
      shared_.log(text);
    }
  }
  if (lastSignalMs_ != 0 && nowMs - lastSignalMs_ < kSignalIntervalMs) return;
  lastSignalMs_ = nowMs;
  diagnostics_.reconnects = reconnects_;
  diagnostics_.signal.add({nowMs / 1000, static_cast<int8_t>(connected ? WiFi.RSSI() : 0)});
  diagnostics_.channel = connected ? WiFi.channel() : 0;
  strlcpy(diagnostics_.bssid, connected ? WiFi.BSSIDstr().c_str() : "",
          sizeof(diagnostics_.bssid));
  diagnostics_.lockedToBssid = credentials_.useBssid;
  wifi_ps_type_t mode = WIFI_PS_NONE;
  diagnostics_.powerSave = esp_wifi_get_ps(&mode) == ESP_OK && mode != WIFI_PS_NONE;
}

void WifiManager::setPowerSave(bool enabled)
{
  WiFi.setSleep(enabled);
  lastSignalMs_ = 0;  // report the new state at once
  shared_.log(enabled ? "Wi-Fi power saving ON (test setting)" : "Wi-Fi power saving OFF");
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

// Moves to another access point of the same network only if it is much stronger.
void WifiManager::finishRoamScan()
{
  const int16_t count = WiFi.scanComplete();
  if (count == WIFI_SCAN_RUNNING) return;
  roamScan_ = false;
  if (count <= 0 || WiFi.status() != WL_CONNECTED) return;

  const int current = WiFi.RSSI();
  int best = -1;
  for (int16_t i = 0; i < count; i++)
  {
    if (WiFi.SSID(i) == credentials_.ssid && (best < 0 || WiFi.RSSI(i) > WiFi.RSSI(best)))
    {
      best = i;
    }
  }
  if (best < 0 || WiFi.RSSI(best) < current + kRoamGainDb) return;

  uint8_t bssid[6];
  memcpy(bssid, WiFi.BSSID(best), sizeof(bssid));
  const int32_t channel = WiFi.channel(best);
  char text[EventLog::kTextSize];
  snprintf(text, sizeof(text), "Moving to a stronger access point: %d to %ld dBm", current,
           static_cast<long>(WiFi.RSSI(best)));
  shared_.log(text);
  WiFi.disconnect(false, false);
  WiFi.begin(credentials_.ssid, credentials_.password, channel, bssid);
}

void WifiManager::startAccessPoint()
{
  // Background reconnection hops channels and disturbs access point clients.
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false);
  WiFi.mode(WIFI_AP_STA);
  const IPAddress ip(192, 168, 4, 1);
  WiFi.softAPConfig(ip, ip, IPAddress(255, 255, 255, 0));
  apActive_ = WiFi.softAP(apSsid_, board::kSetupApPassword);
  if (!apActive_)
  {
    shared_.log("Setup access point failed to start");
    return;
  }
  dns_.start(kDnsPort, "*", ip);
  shared_.log("Setup access point open");
  Serial.printf("[wifi] join \"%s\" with password %s, then open http://192.168.4.1/\n", apSsid_,
                board::kSetupApPassword);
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
  status.openSetup = openSetup();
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
