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

  preferredMode_ = settings::loadTrackingPreference();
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
  const uint32_t nowUs = micros();
  if (lastReadUs_ != 0) diagnostics_.loopGapUs.add(nowUs - lastReadUs_);
  lastReadUs_ = nowUs;
  const size_t waiting = radar_.update(now);
  if (waiting > diagnostics_.maxBacklogBytes) diagnostics_.maxBacklogBytes = waiting;
  if (now - lastDiagnosticsMs_ >= 1000)
  {
    lastDiagnosticsMs_ = now;
    diagnostics_.uartOverflows = radar_.uartOverflows();
    diagnostics_.uartErrors = radar_.uartErrors();
    shared_.publishSensing(diagnostics_, uxTaskGetStackHighWaterMark(nullptr));
  }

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
    handleReport(report);
  }

  runRadarRequest(now);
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
    if (lastComm_ == CommStatus::Online)
    {
      // A radar being configured is silent on purpose.
      if (radar_.sensor().commandBusy())
        diagnostics_.sensorPausesForCommands++;
      else
        diagnostics_.sensorTimeouts++;
    }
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

void AppController::handleReport(const ld2410::SessionReport& report)
{
  sensorAnswered_ |= report.enteredConfig;
  shared_.publishTrace(radar_.sensor().trace());
  refreshSensor();
  shared_.publishSensors(&sensor_, 1);
  console_.printSessionReport(report);
  console_.printTrace(radar_.sensor().trace());
  // Also shown when one read fails, e.g. on older radar firmware.
  if (report.enteredConfig)
  {
    console_.printSensorInfo(sensor_);
  }

  using ld2410::Operation;
  using ld2410::Outcome;
  const bool single = report.outcomeOf(Operation::SetSingleTarget) == Outcome::Ok;
  const bool multi = report.outcomeOf(Operation::SetMultiTarget) == Outcome::Ok;
  if (single || multi)
  {
    // Remember only what the sensor accepted.
    preferredMode_ = single ? ld2410::TrackingMode::Single : ld2410::TrackingMode::Multi;
    preferenceApplied_ = true;
    settings::saveTrackingPreference(preferredMode_);
    shared_.log(single ? "Sensor acknowledged single-target mode"
                       : "Sensor acknowledged multi-target mode");
  }
  if (report.outcomeOf(Operation::ReadTrackingMode) == Outcome::Ok)
  {
    shared_.log(sensor_.tracking.confirmed == ld2410::TrackingMode::Multi
                    ? "Tracking mode read back: multi-target"
                    : "Tracking mode read back: single target");
  }
}

void AppController::runRadarRequest(uint32_t nowMs)
{
  const RadarRequest request = shared_.pendingRadar();
  if (request == RadarRequest::None) return;

  Ld2450Sensor* ld2450 = radar_.ld2450();
  if (ld2450 == nullptr)
  {
    shared_.clearRadarRequest();
    shared_.log("Tracking commands need an LD2450");
    return;
  }
  bool started = true;
  switch (request)
  {
    case RadarRequest::TrackSingle:
      started = ld2450->setTrackingMode(ld2410::TrackingMode::Single, nowMs);
      break;
    case RadarRequest::TrackMulti:
      started = ld2450->setTrackingMode(ld2410::TrackingMode::Multi, nowMs);
      break;
    case RadarRequest::TrackStatus: started = ld2450->queryStatus(nowMs); break;
    case RadarRequest::ResetCounts: ld2450->resetTargetCounts(); break;
    case RadarRequest::None: break;
  }
  // A busy sensor keeps the request waiting for the next pass.
  if (started) shared_.clearRadarRequest();
}

void AppController::readSensorInfoWhenNeeded(uint32_t nowMs)
{
  // Re-apply the user's tracking mode once per start, after the first read.
  Ld2450Sensor* ld2450 = radar_.ld2450();
  if (ld2450 != nullptr && !preferenceApplied_ && sensorAnswered_ &&
      preferredMode_ != ld2410::TrackingMode::Unknown && !ld2450->commandBusy())
  {
    if (sensor_.tracking.confirmed == preferredMode_ ||
        ld2450->setTrackingMode(preferredMode_, nowMs))
    {
      preferenceApplied_ = true;
    }
  }

  // Once the sensor accepts configuration, repeating unanswered reads is
  // pointless and interrupts tracking.
  if (sensorAnswered_ || radar_.sensor().infoComplete() ||
      infoAttempts_ >= kMaxAutomaticInfoReads)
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
