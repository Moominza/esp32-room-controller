#pragma once

// Serial diagnostics: command handling and text reports on the USB console.

#include <Arduino.h>

#include "ConsoleCommands.h"
#include "radar/RadarDriver.h"

namespace room
{
class SerialConsole
{
public:
  explicit SerialConsole(RadarDriver& radar) : radar_(radar) {}

  void printBanner();
  void update(uint32_t nowMs);

  void printLiveLine();
  void printLinkHint();
  void printRadarInfo();
  void printSessionReport(const ld2410::SessionReport& report);

private:
  RadarDriver& radar_;
  LineBuffer input_;

  void execute(Command command, uint32_t nowMs);
  void printHelp();
  void printStatus(uint32_t nowMs);
  void printRadar(uint32_t nowMs);
  void printConfig(uint32_t nowMs);
  void printPins();
  void printGates();
  void printRaw(const uint8_t* data, size_t length);
};
}  // namespace room
