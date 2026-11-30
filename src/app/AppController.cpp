#include "AppController.h"

#include "BoardConfig.h"
#include "net/NetworkTask.h"

namespace room
{
namespace
{
constexpr uint32_t kPublishIntervalMs = 100;
constexpr uint32_t kLivePrintIntervalMs = 2000;
constexpr uint32_t kOfflineHintIntervalMs = 10000;
constexpr uint32_t kFirstInfoReadDelayMs = 1500;  // let the sensor boot
constexpr uint32_t kInfoRetryIntervalMs = 10000;
constexpr uint8_t kMaxAutomaticInfoReads = 2;
}  // namespace

void AppController::begin()
{
  Serial.begin(board::kConsoleBaud);
  shared_.begin();
  settings::prepare();

  DeviceSettings device;
  settings::loadDevice(device);
  shared_.setDevice(device);
  RoomLayout layout;
  settings::loadLayout(layout);
  shared_.setLayout(layout);

  radar_.begin(device.model);
  console_.printBanner();

  const uint64_t mac = ESP.getEfuseMac();
  const uint8_t* b = reinterpret_cast<const uint8_t*>(&mac);
  snprintf(sensor_.info.id, sizeof(sensor_.info.id), "%02x%02x%02x-uart%u", b[3], b[4], b[5],
           board::kRadarUartNumber);
  sensor_.info.model = device.model;
  sensor_.info.transport = Transport::Uart;
  refreshSensor();
  shared_.publishSensors(&sensor_, 1);

  if (!startNetworkTask(shared_))
  {
    shared_.log("Network task could not be started");
  }

  const uint32_t now = millis();
  lastLiveMs_ = now;
  lastHintMs_ = now;
  lastInfoAttemptMs_ = now;
  Serial.println("[radar] UART initialised, waiting for data frames");
}

void AppController::refreshSensor()
{
  const DeviceSettings device = shared_.device();
  strlcpy(sensor_.info.name, device.sensorName, sizeof(sensor_.info.name));
  strlcpy(sensor_.info.room, device.roomName, sizeof(sensor_.info.room));
  radar_.fill(sensor_);
}

void AppController::update()
{
  const uint32_t now = millis();
  radar_.update(now);

  const bool due = now - lastPublishMs_ >= kPublishIntervalMs;
  if (due)
  {
    lastPublishMs_ = now;
    refreshSensor();
    shared_.publishSensors(&sensor_, 1);
    reportChanges(now);
  }

  console_.update(now, sensor_);

  ld2410::SessionReport report;
  if (radar_.sensor().takeReport(report))
  {
    console_.printSessionReport(report);
    // Also shown when one read fails, e.g. on older radar firmware.
    if (report.enteredConfig && report.operations[0] == ld2410::Operation::ReadFirmware)
    {
      refreshSensor();
      console_.printSensorInfo(sensor_);
    }
  }

  readSensorInfoWhenNeeded(now);

  if (shared_.restartDue(now))
  {
    Serial.println("Restarting...");
    Serial.flush();
    ESP.restart();
  }
}

void AppController::reportChanges(uint32_t nowMs)
{
  if (sensor_.comm != lastComm_)
  {
    lastComm_ = sensor_.comm;
    shared_.log(sensor_.online() ? "Sensor online"
                                 : "Sensor offline: presence unavailable");
    lastHintMs_ = nowMs;
  }

  const Presence presence = sensor_.presence();
  if (presence != lastPresence_)
  {
    lastPresence_ = presence;
    if (presence != Presence::Unavailable)
    {
      shared_.log(presence == Presence::Occupied ? "Presence: occupied" : "Presence: clear");
    }
  }

  const RoomLayout layout = shared_.layout();
  for (size_t i = 0; i < kMaxZones; i++)
  {
    const Presence zone = zonePresence(layout, i, sensor_);
    if (zone == lastZones_[i]) continue;
    lastZones_[i] = zone;
    if (zone != Presence::Unavailable)
    {
      char text[EventLog::kTextSize];
      snprintf(text, sizeof(text), "Zone \"%s\": %s", layout.zones[i].name, presenceName(zone));
      shared_.log(text);
    }
  }

  if (sensor_.online())
  {
    if (nowMs - lastLiveMs_ >= kLivePrintIntervalMs)
    {
      lastLiveMs_ = nowMs;
      console_.printLiveLine(sensor_);
    }
  }
  else if (nowMs - lastHintMs_ >= kOfflineHintIntervalMs)
  {
    lastHintMs_ = nowMs;
    Serial.println("[radar] offline");
    console_.printLinkHint(sensor_);
  }
}

void AppController::readSensorInfoWhenNeeded(uint32_t nowMs)
{
  if (radar_.sensor().infoComplete() || infoAttempts_ >= kMaxAutomaticInfoReads)
  {
    return;
  }
  const uint32_t wait = infoAttempts_ == 0 ? kFirstInfoReadDelayMs : kInfoRetryIntervalMs;
  if (nowMs - lastInfoAttemptMs_ >= wait && radar_.sensor().requestInfo(nowMs))
  {
    lastInfoAttemptMs_ = nowMs;
    infoAttempts_++;
  }
}
}  // namespace room
