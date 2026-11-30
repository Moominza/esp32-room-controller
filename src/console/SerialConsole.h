#pragma once

// Serial diagnostics: command handling and text reports on the USB console.
// Stored passwords are never printed.

#include <Arduino.h>

#include "ConsoleCommands.h"
#include "radar/RadarManager.h"
#include "system/SharedState.h"

namespace room
{
class SerialConsole
{
public:
  SerialConsole(RadarManager& radar, SharedState& shared) : radar_(radar), shared_(shared) {}

  void printBanner();
  void update(uint32_t nowMs, const SensorState& sensor);

  void printLiveLine(const SensorState& sensor);
  void printLinkHint(const SensorState& sensor);
  void printSensorInfo(const SensorState& sensor);
  void printSessionReport(const ld2410::SessionReport& report);
  void printTrace(const ld2410::Trace& trace);

private:
  RadarManager& radar_;
  SharedState& shared_;
  LineBuffer input_;

  void execute(Command command, uint32_t nowMs, const SensorState& sensor);
  void printHelp();
  void printStatus(uint32_t nowMs, const SensorState& sensor);
  void printRadar(uint32_t nowMs, const SensorState& sensor);
  void printPins();
  void printGates(const SensorState& sensor);
  void printZones(const SensorState& sensor);
  void printWifi();
  void printRaw(const uint8_t* data, size_t length);
  void selectSensor(SensorModel model);
  void requestTracking(RadarRequest request);
};
}  // namespace room
