#include "Diagnostics.h"

#include <ArduinoJson.h>

namespace room
{
namespace
{
void addStat(JsonObject out, const Stat& stat)
{
  out["count"] = stat.count;
  if (stat.count == 0) return;
  out["last"] = stat.last;
  out["min"] = stat.min;
  out["average"] = stat.average();
  out["max"] = stat.max;
}
}  // namespace

void Stat::add(uint32_t value)
{
  if (count == 0 || value < min) min = value;
  if (value > max) max = value;
  last = value;
  sum += value;
  count++;
}

const char* wifiReasonText(uint8_t reason)
{
  switch (reason)
  {
    case 1: return "unspecified";
    case 2: return "authentication expired";
    case 3: return "access point is leaving";
    case 4: return "association expired";
    case 5: return "too many stations";
    case 6: return "not authenticated";
    case 7: return "not associated";
    case 8: return "left the network";
    case 15: return "4-way handshake timeout";
    case 39: return "timeout";
    case 200: return "beacons lost";
    case 201: return "access point not found";
    case 202: return "authentication failed";
    case 203: return "association failed";
    case 204: return "handshake timeout";
    case 205: return "connection failed";
    default: return "other";
  }
}

std::string diagnosticsJson(const SystemDiagnostics& system, const NetworkDiagnostics& network,
                            const SensingDiagnostics& sensing)
{
  JsonDocument doc;
  JsonObject s = doc["system"].to<JsonObject>();
  s["uptimeS"] = system.uptimeS;
  s["resetReason"] = system.resetReason;
  s["freeHeap"] = system.freeHeap;
  s["minFreeHeap"] = system.minFreeHeap;
  s["largestBlock"] = system.largestBlock;
  s["minLargestBlock"] = system.minLargestBlock;
  s["loopStackFree"] = system.loopStackFree;
  s["loopStackSize"] = system.loopStackSize;
  s["netStackFree"] = system.netStackFree;
  s["netStackSize"] = system.netStackSize;
  s["maxLockWaitUs"] = system.maxLockWaitUs;

  JsonObject w = doc["web"].to<JsonObject>();
  w["requests"] = network.requests;
  w["slowRequests"] = network.slowRequests;
  w["sendFailures"] = network.sendFailures;
  w["silentDropped"] = network.silentDropped;
  addStat(w["requestMs"].to<JsonObject>(), network.requestMs);
  addStat(w["connectionMs"].to<JsonObject>(), network.connectionMs);

  JsonObject f = doc["wifi"].to<JsonObject>();
  f["disconnects"] = network.disconnects;
  f["reconnects"] = network.reconnects;
  f["channel"] = network.channel;
  f["bssid"] = network.bssid;
  f["lockedToBssid"] = network.lockedToBssid;
  f["powerSave"] = network.powerSave;
  JsonArray signal = f["signal"].to<JsonArray>();
  for (size_t i = 0; i < network.signal.size(); i++)
  {
    JsonArray pair = signal.add<JsonArray>();
    pair.add(network.signal.at(i).uptimeS);
    pair.add(network.signal.at(i).rssi);
  }
  JsonArray reasons = f["reasons"].to<JsonArray>();
  for (size_t i = 0; i < network.reasons.size(); i++)
  {
    JsonObject item = reasons.add<JsonObject>();
    item["uptimeS"] = network.reasons.at(i).uptimeS;
    item["code"] = network.reasons.at(i).reason;
    item["text"] = wifiReasonText(network.reasons.at(i).reason);
  }

  JsonObject r = doc["radar"].to<JsonObject>();
  r["bytes"] = system.uartBytes;
  r["validFrames"] = system.validFrames;
  r["invalidFrames"] = system.invalidFrames;
  addStat(r["loopGapUs"].to<JsonObject>(), sensing.loopGapUs);
  r["maxBacklogBytes"] = sensing.maxBacklogBytes;
  r["uartOverflows"] = sensing.uartOverflows;
  r["uartErrors"] = sensing.uartErrors;
  r["sensorTimeouts"] = sensing.sensorTimeouts;
  r["sensorPausesForCommands"] = sensing.sensorPausesForCommands;

  std::string out;
  serializeJson(doc, out);
  return out;
}
}  // namespace room
