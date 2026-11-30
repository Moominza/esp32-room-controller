#pragma once

// JSON for the web API. Portable so that it can be tested on a PC.
// Nothing here receives passwords or keys.

#include <stddef.h>
#include <stdint.h>

#include <string>

#include "EventLog.h"
#include "Ld2410Trace.h"
#include "RoomLayout.h"
#include "SensorModel.h"

namespace room
{
struct NetworkStatus
{
  char mode[16] = "starting";  // starting, connecting, connected, setup_ap
  char ssid[33] = "";
  char ip[16] = "";
  char hostname[32] = "";
  char apSsid[33] = "";
  char apIp[16] = "";
  bool connected = false;
  bool apOpen = false;
  bool openSetup = false;  // Wi-Fi setup over the hotspot needs no sign-in
  bool hasCredentials = false;
  int rssi = 0;
  uint8_t apClients = 0;
  uint32_t reconnects = 0;
};

struct DeviceStatus
{
  char name[kNameSize] = "";
  const char* version = "";
  const char* resetReason = "";
  uint32_t uptimeMs = 0;
  uint32_t freeHeap = 0;
  uint32_t minFreeHeap = 0;
};

const char* outcomeName(ld2410::Outcome outcome);
// "AA BB CC"; truncates to fit.
void formatHex(const uint8_t* data, size_t length, char* out, size_t size);
std::string traceJson(const ld2410::Trace& trace);
std::string statusJson(const DeviceStatus& device, const NetworkStatus& network,
                       const SensorState* sensors, size_t sensorCount, const RoomLayout& layout,
                       uint32_t layoutRevision, uint32_t nowMs);
std::string layoutJson(const RoomLayout& layout, uint32_t revision);
// Parses the body of a layout update. Returns nullptr and fills out on success,
// otherwise a message for the user; out is then unchanged.
const char* parseLayoutJson(const char* body, RoomLayout& out);
std::string eventsJson(const EventLog& log);
}  // namespace room
