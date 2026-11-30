#include "WebInterface.h"

#include <ArduinoJson.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_system.h>

#include "SettingsValidation.h"
#include "Version.h"
#include "net/NetworkTask.h"
#include "system/ResetReason.h"

// Embedded by board_build.embed_files (see platformio.ini). The .gz files are
// written by scripts/gzip_web.py and sent with Content-Encoding: gzip.
extern const uint8_t kIndexStart[] asm("_binary_web_dist_index_html_gz_start");
extern const uint8_t kIndexEnd[] asm("_binary_web_dist_index_html_gz_end");
extern const uint8_t kCssStart[] asm("_binary_web_dist_app_css_gz_start");
extern const uint8_t kCssEnd[] asm("_binary_web_dist_app_css_gz_end");
extern const uint8_t kJsStart[] asm("_binary_web_dist_app_js_gz_start");
extern const uint8_t kJsEnd[] asm("_binary_web_dist_app_js_gz_end");
extern const uint8_t kLogoStart[] asm("_binary_web_logo_png_start");
extern const uint8_t kLogoEnd[] asm("_binary_web_logo_png_end");

namespace room
{
namespace
{
constexpr const char* kUser = "admin";
constexpr const char* kRealm = "Room Controller";
constexpr const char* kChangeHeader = "X-Room-Request";
constexpr size_t kMaxBody = 2048;
constexpr uint32_t kRestartDelayMs = 1500;
constexpr uint32_t kSlowRequestMs = 1000;
constexpr size_t kCapturePage = 1400;  // bytes of text per download request
// Changes with every build, so browsers can keep the page files until then.
constexpr const char* kAssetTag = "\"" __DATE__ " " __TIME__ "\"";
}  // namespace

void WebInterface::begin()
{
  static const char* headers[] = {kChangeHeader, "If-None-Match"};
  server_.collectHeaders(headers, 2);
  server_.on("/api/diagnostics", HTTP_GET, [this] { handleDiagnostics(); });
  server_.on("/api/diagnostics/power-save", HTTP_POST, [this] {
    if (!requireChange()) return;
    const String mode = server_.arg("mode");
    if (mode != "on" && mode != "off")
    {
      sendResult(400, "Mode must be on or off");
      return;
    }
    wifi_.setPowerSave(mode == "on");
    sendResult(200, "Applied until the next restart");
  });

  server_.on("/", HTTP_GET, [this] {
    sendAsset("text/html; charset=utf-8", kIndexStart, kIndexEnd, true);
  });
  server_.on("/app.css", HTTP_GET,
             [this] { sendAsset("text/css; charset=utf-8", kCssStart, kCssEnd, true); });
  server_.on("/app.js", HTTP_GET, [this] {
    sendAsset("application/javascript; charset=utf-8", kJsStart, kJsEnd, true);
  });
  server_.on("/logo.png", HTTP_GET,
             [this] { sendAsset("image/png", kLogoStart, kLogoEnd, false); });

  server_.on("/api/status", HTTP_GET, [this] { handleStatus(); });
  server_.on("/api/events", HTTP_GET, [this] { sendJson(200, shared_.eventsAsJson()); });
  server_.on("/api/layout", HTTP_GET, [this] {
    uint32_t revision = 0;
    const RoomLayout layout = shared_.layout(&revision);
    sendJson(200, layoutJson(layout, revision));
  });
  server_.on("/api/layout", HTTP_POST, [this] { handleSaveLayout(); });
  server_.on("/api/config", HTTP_GET, [this] { handleConfig(); });
  server_.on("/api/settings", HTTP_POST, [this] { handleSaveSettings(); });
  server_.on("/api/wifi/scan", HTTP_GET, [this] { handleScanResults(); });
  server_.on("/api/wifi/scan", HTTP_POST, [this] {
    if (!requireChangeOrSetup()) return;
    wifi_.startScan();
    sendResult(200, "Scanning");
  });
  server_.on("/api/wifi/save", HTTP_POST, [this] { handleWifiSave(); });
  server_.on("/api/wifi/forget", HTTP_POST, [this] { handleWifiForget(); });
  server_.on("/api/restart", HTTP_POST, [this] {
    if (!requireChange()) return;
    shared_.log("Restart requested from the web page");
    sendResult(200, "Restarting");
    shared_.requestRestart(kRestartDelayMs);
  });
  server_.on("/api/radar", HTTP_GET, [this] { handleRadarDiagnostics(); });
  server_.on("/api/radar/tracking", HTTP_POST, [this] { handleTracking(); });
  server_.on("/api/radar/query", HTTP_POST, [this] {
    if (requireChange()) queueRadar(RadarRequest::TrackStatus);
  });
  server_.on("/api/radar/counts/reset", HTTP_POST, [this] {
    if (requireChange()) queueRadar(RadarRequest::ResetCounts);
  });
  server_.on("/api/radar/capture", HTTP_POST, [this] { handleCaptureControl(); });
  server_.on("/api/radar/capture", HTTP_GET, [this] { handleCaptureDownload(); });
  server_.addHandler(&updateHandler_);  // POST /api/update
  server_.onNotFound([this] { handleNotFound(); });
  server_.begin();
}

void WebInterface::update()
{
  served_ = false;
  const uint32_t started = millis();
  server_.handleClient();
  if (served_)
  {
    NetworkDiagnostics& d = wifi_.diagnostics();
    d.requestMs.add(millis() - started);
  }
  const uint32_t now = millis();
  if (now - lastSystemSampleMs_ >= 1000)
  {
    lastSystemSampleMs_ = now;
    const uint32_t largest = ESP.getMaxAllocHeap();
    if (minLargestBlock_ == 0 || largest < minLargestBlock_) minLargestBlock_ = largest;
    wifi_.diagnostics().silentDropped = server_.silentDropped();
    wifi_.diagnostics().sendFailures = server_.sendFailures();
  }
}

// Called by the reply functions, after the data has been handed to the stack.
void WebInterface::noteReply()
{
  served_ = true;
  NetworkDiagnostics& d = wifi_.diagnostics();
  const uint32_t age = server_.connectionAgeMs();
  d.requests++;
  d.connectionMs.add(age);
  if (age >= kSlowRequestMs) d.slowRequests++;
}

void WebInterface::handleDiagnostics()
{
  SystemDiagnostics system;
  system.uptimeS = millis() / 1000;
  system.resetReason = resetReasonText(esp_reset_reason());
  system.freeHeap = ESP.getFreeHeap();
  system.minFreeHeap = ESP.getMinFreeHeap();
  system.largestBlock = ESP.getMaxAllocHeap();
  system.minLargestBlock = minLargestBlock_;
  uint32_t loopStack = 0;
  const SensingDiagnostics sensing = shared_.sensing(&loopStack);
  system.loopStackFree = loopStack;
  system.loopStackSize = getArduinoLoopTaskStackSize();
  system.netStackFree = uxTaskGetStackHighWaterMark(nullptr);
  system.netStackSize = kNetworkStackBytes;
  system.maxLockWaitUs = shared_.maxLockWaitUs();
  SensorState sensors[kMaxSensors];
  if (shared_.sensors(sensors) > 0)
  {
    system.validFrames = sensors[0].stats.validFrames;
    system.invalidFrames = sensors[0].stats.invalidFrames;
    system.uartBytes = sensors[0].stats.bytes;
  }
  wifi_.diagnostics().silentDropped = server_.silentDropped();
  wifi_.diagnostics().sendFailures = server_.sendFailures();
  sendJson(200, diagnosticsJson(system, wifi_.diagnostics(), sensing));
}

void WebInterface::securityHeaders()
{
  server_.sendHeader("X-Content-Type-Options", "nosniff");
  server_.sendHeader("X-Frame-Options", "DENY");
  server_.sendHeader("Referrer-Policy", "no-referrer");
  // Nothing is loaded from outside this device.
  server_.sendHeader("Content-Security-Policy", "default-src 'self'");
}

void WebInterface::sendAsset(const char* type, const uint8_t* start, const uint8_t* end,
                             bool gzipped)
{
  securityHeaders();
  // The browser revalidates, and downloads again only after a new build.
  server_.sendHeader("Cache-Control", "no-cache");
  server_.sendHeader("ETag", kAssetTag);
  if (server_.header("If-None-Match") == kAssetTag)
  {
    server_.send(304, type, "");
  }
  else
  {
    if (gzipped) server_.sendHeader("Content-Encoding", "gzip");
    server_.send_P(200, type, reinterpret_cast<const char*>(start),
                   static_cast<size_t>(end - start));
  }
  noteReply();
}

void WebInterface::sendJson(int code, const std::string& body)
{
  securityHeaders();
  server_.sendHeader("Cache-Control", "no-store");
  server_.send(code, "application/json", body.c_str());
  noteReply();
}

void WebInterface::sendResult(int code, const char* message)
{
  JsonDocument doc;
  doc["ok"] = code == 200;
  doc["message"] = message;
  std::string body;
  serializeJson(doc, body);
  sendJson(code, body);
}

bool WebInterface::requireAdmin()
{
  if (server_.authenticate(kUser, wifi_.setupKey())) return true;
  server_.requestAuthentication(DIGEST_AUTH, kRealm);
  return false;
}

bool WebInterface::requireChange()
{
  if (server_.header(kChangeHeader) != "1")
  {
    sendResult(403, "Missing request header");
    return false;
  }
  return requireAdmin();
}

// Called repeatedly while a multipart body arrives. Nothing is written to flash
// unless the request is authorised from its first part.
void WebInterface::handleUpdateData()
{
  HTTPUpload& upload = server_.upload();
  if (upload.status == UPLOAD_FILE_START)
  {
    updateSucceeded_ = false;
    updateAllowed_ =
        server_.header(kChangeHeader) == "1" && server_.authenticate(kUser, wifi_.setupKey());
    if (!updateAllowed_) return;
    shared_.log("Firmware update started");
    // A connection that vanished can leave an earlier attempt open.
    if (Update.isRunning()) Update.abort();
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
  }
  else if (!updateAllowed_)
  {
    return;
  }
  else if (upload.status == UPLOAD_FILE_WRITE)
  {
    if (!Update.hasError() &&
        Update.write(upload.buf, upload.currentSize) != upload.currentSize)
    {
      Update.printError(Serial);
    }
  }
  else if (upload.status == UPLOAD_FILE_END)
  {
    updateSucceeded_ = !Update.hasError() && Update.end(true);
    if (!updateSucceeded_) Update.printError(Serial);
  }
  else if (upload.status == UPLOAD_FILE_ABORTED)
  {
    Update.abort();
    updateAllowed_ = false;
    shared_.log("Firmware update aborted");
  }
}

void WebInterface::handleUpdateFinished()
{
  const bool allowed = updateAllowed_;
  const bool succeeded = updateSucceeded_;
  updateAllowed_ = false;
  updateSucceeded_ = false;
  if (!allowed)
  {
    if (requireChange()) sendResult(400, "No firmware file received");
    return;
  }
  if (!succeeded)
  {
    Update.abort();
    shared_.log("Firmware update failed");
    sendResult(500, "Update failed. The current firmware is unchanged");
    return;
  }
  shared_.log("Firmware update installed");
  sendResult(200, "Update installed. Restarting");
  shared_.requestRestart(kRestartDelayMs);
}

bool WebInterface::fromOpenSetup()
{
  return wifi_.openSetup() && server_.client().localIP() == WiFi.softAPIP();
}

bool WebInterface::requireAdminOrSetup()
{
  return fromOpenSetup() || requireAdmin();
}

bool WebInterface::requireChangeOrSetup()
{
  if (server_.header(kChangeHeader) != "1")
  {
    sendResult(403, "Missing request header");
    return false;
  }
  return requireAdminOrSetup();
}

void WebInterface::handleStatus()
{
  const DeviceSettings device = shared_.device();
  DeviceStatus status;
  strlcpy(status.name, device.deviceName, sizeof(status.name));
  status.version = ROOM_FIRMWARE_VERSION;
  status.resetReason = resetReasonText(esp_reset_reason());
  status.uptimeMs = millis();
  status.freeHeap = ESP.getFreeHeap();
  status.minFreeHeap = ESP.getMinFreeHeap();

  SensorState sensors[kMaxSensors];
  const size_t count = shared_.sensors(sensors);
  uint32_t revision = 0;
  const RoomLayout layout = shared_.layout(&revision);
  sendJson(200, statusJson(status, shared_.network(), sensors, count, layout, revision, millis()));
}

void WebInterface::handleConfig()
{
  if (!requireAdminOrSetup()) return;
  const DeviceSettings device = shared_.device();
  const WifiCredentials& wifi = wifi_.credentials();
  JsonDocument doc;
  doc["deviceName"] = device.deviceName;
  doc["sensorName"] = device.sensorName;
  doc["roomName"] = device.roomName;
  doc["model"] = modelName(device.model);
  JsonObject w = doc["wifi"].to<JsonObject>();
  w["ssid"] = wifi.ssid;
  w["bssid"] = wifi.bssid;
  w["channel"] = wifi.channel;
  w["useBssid"] = wifi.useBssid;
  w["passwordSet"] = wifi.password[0] != '\0';  // the password itself is never sent
  std::string body;
  serializeJson(doc, body);
  sendJson(200, body);
}

void WebInterface::handleSaveSettings()
{
  if (!requireChangeOrSetup()) return;
  const DeviceSettings current = shared_.device();
  DeviceSettings next = current;
  const String deviceName = server_.arg("deviceName");
  const String sensorName = server_.arg("sensorName");
  const String roomName = server_.arg("roomName");
  if (!validName(deviceName.c_str()) || !validName(sensorName.c_str()) ||
      !validName(roomName.c_str()))
  {
    sendResult(400, "Names need 1 to 32 characters");
    return;
  }
  SensorModel model;
  if (!parseModel(server_.arg("model").c_str(), model) || !isLocalUartModel(model))
  {
    sendResult(400, "Choose LD2450 or LD2410C for the local sensor");
    return;
  }
  strlcpy(next.deviceName, deviceName.c_str(), kNameSize);
  strlcpy(next.sensorName, sensorName.c_str(), kNameSize);
  strlcpy(next.roomName, roomName.c_str(), kNameSize);
  next.model = model;
  if (!settings::saveDevice(next))
  {
    sendResult(500, "Settings could not be stored");
    return;
  }
  shared_.log("Device settings saved");
  if (model != current.model)
  {
    // The driver is selected at start-up; keep reporting the old one until then.
    sendResult(200, "Saved. Restarting with the new sensor type");
    shared_.requestRestart(kRestartDelayMs);
    return;
  }
  shared_.setDevice(next);
  sendResult(200, "Saved");
}

void WebInterface::handleSaveLayout()
{
  if (!requireChange()) return;
  const String body = server_.arg("plain");
  if (body.length() == 0 || body.length() > kMaxBody)
  {
    sendResult(400, "Request body is missing or too large");
    return;
  }
  RoomLayout layout;
  const char* error = parseLayoutJson(body.c_str(), layout);
  if (error != nullptr)
  {
    sendResult(400, error);
    return;
  }
  if (!settings::saveLayout(layout))
  {
    sendResult(500, "Layout could not be stored");
    return;
  }
  shared_.setLayout(layout);
  shared_.log("Room layout and zones saved");
  sendResult(200, "Saved");
}

void WebInterface::queueRadar(RadarRequest request)
{
  if (shared_.device().model != SensorModel::Ld2450)
  {
    sendResult(400, "The local sensor is not an LD2450");
  }
  else if (shared_.requestRadar(request))
  {
    sendResult(200, "Command queued. The confirmed result appears below");
  }
  else
  {
    sendResult(409, "Another radar command is waiting. Try again");
  }
}

void WebInterface::handleTracking()
{
  if (!requireChange()) return;
  const String mode = server_.arg("mode");
  if (mode == "single")
  {
    queueRadar(RadarRequest::TrackSingle);
  }
  else if (mode == "multi")
  {
    queueRadar(RadarRequest::TrackMulti);
  }
  else
  {
    sendResult(400, "Mode must be single or multi");
  }
}

// Recording state and the bytes of the latest command session.
void WebInterface::handleRadarDiagnostics()
{
  const CaptureLog& capture = shared_.capture();
  char head[160];
  snprintf(head, sizeof(head),
           "{\"capture\":{\"recording\":%s,\"full\":%s,\"bytes\":%u,\"capacity\":%u,"
           "\"seconds\":%lu},",
           capture.recording() ? "true" : "false", capture.full() ? "true" : "false",
           static_cast<unsigned>(capture.buffer().used()),
           static_cast<unsigned>(capture.buffer().capacity()),
           static_cast<unsigned long>(capture.buffer().durationMs() / 1000));
  const std::string trace = shared_.traceAsJson();  // {"trace":[...]}
  sendJson(200, std::string(head) + trace.substr(1));
}

void WebInterface::handleCaptureControl()
{
  if (!requireChange()) return;
  const String action = server_.arg("action");
  if (action == "start")
  {
    if (!shared_.capture().start())
    {
      sendResult(500, "Not enough free memory to record");
      return;
    }
    shared_.log("Raw radar recording started");
    sendResult(200, "Recording");
  }
  else if (action == "stop")
  {
    shared_.capture().stop();
    shared_.log("Raw radar recording stopped");
    sendResult(200, "Stopped");
  }
  else
  {
    sendResult(400, "Action must be start or stop");
  }
}

// One line per record: milliseconds, then the bytes in hex. The recording is
// fetched in small pages (?offset=N, next offset in X-Next-Offset), so that a
// weak link only has to repeat a page, not the whole file.
void WebInterface::handleCaptureDownload()
{
  const CaptureLog& capture = shared_.capture();
  if (capture.recording())
  {
    sendResult(409, "Stop the recording before downloading it");
    return;
  }
  const long requested = server_.arg("offset").toInt();
  size_t offset = requested > 0 ? static_cast<size_t>(requested) : 0;
  String page;
  page.reserve(kCapturePage + 800);
  uint32_t ms = 0;
  const uint8_t* data = nullptr;
  size_t length = 0;
  char hex[3 * 255 + 1];
  while (page.length() < kCapturePage && capture.buffer().read(offset, ms, data, length))
  {
    formatHex(data, length, hex, sizeof(hex));
    page += ms;
    page += ',';
    page += hex;
    page += '\n';
  }
  securityHeaders();
  server_.sendHeader("Cache-Control", "no-store");
  server_.sendHeader("X-Next-Offset", String(offset));
  server_.sendHeader("X-Total", String(capture.buffer().used()));
  server_.send(200, "text/plain", page);
  noteReply();
}

void WebInterface::handleScanResults()
{
  if (!requireAdminOrSetup()) return;
  const int16_t count = WiFi.scanComplete();
  JsonDocument doc;
  doc["scanning"] = count == WIFI_SCAN_RUNNING;
  JsonArray list = doc["networks"].to<JsonArray>();
  for (int16_t i = 0; i < count && i < 20; i++)
  {
    JsonObject item = list.add<JsonObject>();
    item["ssid"] = WiFi.SSID(i);
    item["bssid"] = WiFi.BSSIDstr(i);
    item["rssi"] = WiFi.RSSI(i);
    item["channel"] = WiFi.channel(i);
    item["secure"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
  }
  std::string body;
  serializeJson(doc, body);
  sendJson(200, body);
}

void WebInterface::handleWifiSave()
{
  if (!requireChangeOrSetup()) return;
  const String ssid = server_.arg("ssid");
  String password = server_.arg("password");
  const bool open = server_.arg("open") == "1";
  const bool useBssid = server_.arg("useBssid") == "1";
  const String bssid = server_.arg("bssid");
  const WifiCredentials& current = wifi_.credentials();

  if (!validSsid(ssid.c_str()))
  {
    sendResult(400, "Enter a network name of 1 to 32 characters");
    return;
  }
  if (open)
  {
    password = "";
  }
  else if (password.length() == 0)
  {
    if (ssid != current.ssid || current.password[0] == '\0')
    {
      sendResult(400, "Enter the Wi-Fi password, or tick open network");
      return;
    }
    password = current.password;  // blank keeps the stored password
  }
  if (!validWifiPassword(password.c_str()))
  {
    sendResult(400, "Wi-Fi passwords have 8 to 63 characters");
    return;
  }
  uint8_t parsed[6];
  if (useBssid && !parseBssid(bssid.c_str(), parsed))
  {
    sendResult(400, "To lock to an access point, enter its address as AA:BB:CC:DD:EE:FF");
    return;
  }

  WifiCredentials next;
  strlcpy(next.ssid, ssid.c_str(), sizeof(next.ssid));
  strlcpy(next.password, password.c_str(), sizeof(next.password));
  if (useBssid)
  {
    strlcpy(next.bssid, bssid.c_str(), sizeof(next.bssid));
    next.channel = server_.arg("channel").toInt();
    if (next.channel < 0 || next.channel > 14) next.channel = 0;
    next.useBssid = true;
  }
  if (!settings::saveWifi(next))
  {
    sendResult(500, "Wi-Fi settings did not read back correctly; not restarting");
    return;
  }
  shared_.log("Wi-Fi settings saved");
  sendResult(200, "Saved. Restarting to connect");
  shared_.requestRestart(kRestartDelayMs);
}

void WebInterface::handleWifiForget()
{
  if (!requireChange()) return;
  settings::forgetWifi();
  shared_.log("Wi-Fi settings removed");
  sendResult(200, "Removed. Restarting into setup mode");
  shared_.requestRestart(kRestartDelayMs);
}

void WebInterface::handleNotFound()
{
  // Captive portal: send setup access point clients to the dashboard.
  if (shared_.network().apOpen && server_.client().localIP() == WiFi.softAPIP())
  {
    server_.sendHeader("Location", "http://192.168.4.1/", true);
    server_.send(302, "text/plain", "");
    return;
  }
  sendResult(404, "Not found");
}
}  // namespace room
