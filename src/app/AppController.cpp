#include "AppController.h"

#include "BoardConfig.h"

namespace room
{
namespace
{
constexpr uint32_t kLivePrintIntervalMs = 1000;
constexpr uint32_t kOfflineHintIntervalMs = 5000;
constexpr uint32_t kFirstInfoReadDelayMs = 1500;  // let the sensor boot
constexpr uint32_t kInfoRetryIntervalMs = 10000;
constexpr uint8_t kMaxAutomaticInfoReads = 5;
}  // namespace

void AppController::begin()
{
  Serial.begin(board::kConsoleBaud);
  console_.printBanner();

  const uint32_t now = millis();
  radar_.begin(now);
  lastLiveMs_ = now;
  lastHintMs_ = now;
  lastInfoAttemptMs_ = now;
  Serial.println("[radar] UART initialised, waiting for data frames");
}

void AppController::update()
{
  const uint32_t now = millis();
  radar_.update(now);
  console_.update(now);

  ld2410::SessionReport report;
  if (radar_.takeReport(report))
  {
    console_.printSessionReport(report);
    // Also shown when one read fails, e.g. resolution on older radar firmware.
    if (report.enteredConfig && report.operations[0] == ld2410::Operation::ReadFirmware)
    {
      console_.printRadarInfo();
    }
  }

  reportRadarChanges(now);
  readRadarInfoWhenNeeded(now);
}

void AppController::reportRadarChanges(uint32_t nowMs)
{
  const bool online = radar_.link().online();
  if (online != wasOnline_)
  {
    wasOnline_ = online;
    if (online)
    {
      Serial.println("[radar] ONLINE: valid data frames received");
    }
    else if (!radar_.commandBusy())
    {
      Serial.println("[radar] OFFLINE: no valid data frame, measurements unavailable");
    }
    lastHintMs_ = nowMs;
  }

  if (online)
  {
    const uint8_t state = radar_.link().measurement().targetState;
    const bool changed = state != lastTargetState_;
    lastTargetState_ = state;
    if (changed || nowMs - lastLiveMs_ >= kLivePrintIntervalMs)
    {
      lastLiveMs_ = nowMs;
      console_.printLiveLine();
    }
  }
  else if (nowMs - lastHintMs_ >= kOfflineHintIntervalMs)
  {
    lastHintMs_ = nowMs;
    Serial.println("[radar] offline");
    console_.printLinkHint();
  }
}

void AppController::readRadarInfoWhenNeeded(uint32_t nowMs)
{
  const bool complete = radar_.firmware().valid && radar_.parameters().valid;
  if (complete || infoAttempts_ >= kMaxAutomaticInfoReads)
  {
    return;
  }
  const uint32_t wait = infoAttempts_ == 0 ? kFirstInfoReadDelayMs : kInfoRetryIntervalMs;
  if (nowMs - lastInfoAttemptMs_ >= wait && radar_.requestInfo(nowMs))
  {
    lastInfoAttemptMs_ = nowMs;
    infoAttempts_++;
  }
}
}  // namespace room
