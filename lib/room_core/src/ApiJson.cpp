#include "ApiJson.h"

#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>

namespace room
{
namespace
{
void addEnergies(JsonArray out, const uint8_t* values, uint8_t count)
{
  for (uint8_t i = 0; i < count; i++)
  {
    out.add(values[i]);
  }
}

void addTracking(JsonObject out, const SensorState& sensor, const RoomLayout& layout)
{
  switch (sensor.trackingMode)
  {
    case ld2410::TrackingMode::Single: out["mode"] = "single"; break;
    case ld2410::TrackingMode::Multi: out["mode"] = "multi"; break;
    case ld2410::TrackingMode::Unknown: out["mode"] = nullptr; break;
  }

  if (!sensor.online())
  {
    out["targetCount"] = nullptr;
    out["targets"] = nullptr;
  }
  else
  {
    out["targetCount"] = sensor.ld2450.targetCount();
    JsonArray targets = out["targets"].to<JsonArray>();
    for (uint8_t i = 0; i < ld2450::kMaxTargets; i++)
    {
      const ld2450::Target& t = sensor.ld2450.targets[i];
      if (!t.present) continue;
      const Point point = toRoom(layout, t.xMm, t.yMm);
      JsonObject item = targets.add<JsonObject>();
      item["id"] = i + 1;
      item["x"] = t.xMm;
      item["y"] = t.yMm;
      item["speed"] = t.speedCmS;
      item["distance"] = ld2450::distanceMm(t);
      item["angle"] = static_cast<int>(ld2450::angleDegrees(t));
      item["resolution"] = t.resolutionMm;
      item["roomX"] = point.x;
      item["roomY"] = point.y;
      item["inRoom"] = insideRoom(layout, point);
    }
  }

  JsonArray zones = out["zones"].to<JsonArray>();
  for (size_t i = 0; i < kMaxZones; i++)
  {
    if (!layout.zones[i].enabled) continue;
    JsonObject item = zones.add<JsonObject>();
    item["index"] = i;
    item["name"] = layout.zones[i].name;
    item["presence"] = presenceName(zonePresence(layout, i, sensor));
  }
}

void addGates(JsonObject out, const SensorState& sensor)
{
  const ld2410::Measurement& m = sensor.ld2410;
  if (!sensor.online())
  {
    out["measurement"] = nullptr;
  }
  else
  {
    JsonObject data = out["measurement"].to<JsonObject>();
    data["movingDistance"] = m.movingDistanceCm;
    data["movingEnergy"] = m.movingEnergy;
    data["stationaryDistance"] = m.stationaryDistanceCm;
    data["stationaryEnergy"] = m.stationaryEnergy;
    data["detectionDistance"] = m.detectionDistanceCm;
    data["engineering"] = m.engineering;
    if (m.engineering)
    {
      addEnergies(data["movingGates"].to<JsonArray>(), m.movingGateEnergy, m.movingGateCount);
      addEnergies(data["stationaryGates"].to<JsonArray>(), m.stationaryGateEnergy,
                  m.stationaryGateCount);
    }
  }

  const ld2410::Parameters& p = sensor.parameters;
  if (!p.valid)
  {
    out["settings"] = nullptr;
    return;
  }
  JsonObject settings = out["settings"].to<JsonObject>();
  settings["maxMovingGate"] = p.maxMovingGate;
  settings["maxStationaryGate"] = p.maxStationaryGate;
  settings["timeout"] = p.timeoutSeconds;
  if (sensor.resolution == ld2410::Resolution::Unknown)
  {
    settings["gateCm"] = nullptr;
  }
  else
  {
    settings["gateCm"] = sensor.resolution == ld2410::Resolution::Cm75 ? 75 : 20;
  }
  addEnergies(settings["movingSensitivity"].to<JsonArray>(), p.movingSensitivity, p.maxGate + 1);
  addEnergies(settings["stationarySensitivity"].to<JsonArray>(), p.stationarySensitivity,
              p.maxGate + 1);
}

void addSensor(JsonObject out, const SensorState& sensor, const RoomLayout& layout, uint32_t nowMs)
{
  out["id"] = sensor.info.id;
  out["name"] = sensor.info.name;
  out["room"] = sensor.info.room;
  out["model"] = modelName(sensor.info.model);
  out["transport"] = transportName(sensor.info.transport);
  out["comm"] = commName(sensor.comm);
  out["presence"] = presenceName(sensor.presence());
  if (sensor.online())
  {
    out["moving"] = sensor.moving();
    out["stationary"] = sensor.stationary();
  }
  else
  {
    out["moving"] = nullptr;
    out["stationary"] = nullptr;
  }
  if (sensor.comm == CommStatus::NeverSeen)
  {
    out["lastUpdateAgeMs"] = nullptr;
  }
  else
  {
    out["lastUpdateAgeMs"] = nowMs - sensor.lastUpdateMs;
  }

  if (sensor.firmware.valid)
  {
    char version[24];
    snprintf(version, sizeof(version), "V%u.%02X.%08lX", sensor.firmware.major,
             sensor.firmware.minor, static_cast<unsigned long>(sensor.firmware.build));
    out["firmware"] = version;
  }
  else
  {
    out["firmware"] = nullptr;
  }

  const Capabilities capabilities = capabilitiesOf(sensor.info.model);
  JsonObject can = out["capabilities"].to<JsonObject>();
  can["tracking"] = capabilities.tracking;
  can["distanceGates"] = capabilities.distanceGates;
  can["outPin"] = capabilities.outPin;

  if (capabilities.outPin && sensor.outPin >= 0)
  {
    out["outPin"] = sensor.outPin;
  }

  JsonObject stats = out["stats"].to<JsonObject>();
  stats["bytes"] = sensor.stats.bytes;
  stats["validFrames"] = sensor.stats.validFrames;
  stats["invalidFrames"] = sensor.stats.invalidFrames;
  stats["ackFrames"] = sensor.stats.ackFrames;

  if (capabilities.tracking) addTracking(out["tracking"].to<JsonObject>(), sensor, layout);
  if (capabilities.distanceGates) addGates(out["gates"].to<JsonObject>(), sensor);
}

void copyName(char* destination, size_t size, const char* source)
{
  strncpy(destination, source, size - 1);
  destination[size - 1] = '\0';
}

bool readInt(JsonVariantConst value, int32_t& out)
{
  if (!value.is<int32_t>()) return false;
  out = value.as<int32_t>();
  return true;
}
}  // namespace

std::string statusJson(const DeviceStatus& device, const NetworkStatus& network,
                       const SensorState* sensors, size_t sensorCount, const RoomLayout& layout,
                       uint32_t layoutRevision, uint32_t nowMs)
{
  JsonDocument doc;
  JsonObject d = doc["device"].to<JsonObject>();
  d["name"] = device.name;
  d["version"] = device.version;
  d["resetReason"] = device.resetReason;
  d["uptimeS"] = device.uptimeMs / 1000;
  d["freeHeap"] = device.freeHeap;
  d["minFreeHeap"] = device.minFreeHeap;

  JsonObject n = doc["network"].to<JsonObject>();
  n["mode"] = network.mode;
  n["connected"] = network.connected;
  n["ssid"] = network.ssid;
  n["ip"] = network.ip;
  n["hostname"] = network.hostname;
  if (network.connected)
  {
    n["rssi"] = network.rssi;
  }
  else
  {
    n["rssi"] = nullptr;
  }
  n["apOpen"] = network.apOpen;
  n["apSsid"] = network.apSsid;
  n["apIp"] = network.apIp;
  n["apClients"] = network.apClients;
  n["reconnects"] = network.reconnects;

  doc["layoutRevision"] = layoutRevision;
  JsonArray list = doc["sensors"].to<JsonArray>();
  for (size_t i = 0; i < sensorCount; i++)
  {
    addSensor(list.add<JsonObject>(), sensors[i], layout, nowMs);
  }

  std::string out;
  serializeJson(doc, out);
  return out;
}

std::string layoutJson(const RoomLayout& layout, uint32_t revision)
{
  JsonDocument doc;
  doc["revision"] = revision;
  doc["width"] = layout.widthMm;
  doc["depth"] = layout.depthMm;
  doc["sensorX"] = layout.sensorXMm;
  doc["sensorY"] = layout.sensorYMm;
  doc["heading"] = layout.headingDeg;
  doc["mirrorX"] = layout.mirrorX;
  JsonArray zones = doc["zones"].to<JsonArray>();
  for (const Zone& zone : layout.zones)
  {
    JsonObject item = zones.add<JsonObject>();
    item["enabled"] = zone.enabled;
    item["name"] = zone.name;
    item["x"] = zone.x;
    item["y"] = zone.y;
    item["width"] = zone.width;
    item["depth"] = zone.depth;
  }
  std::string out;
  serializeJson(doc, out);
  return out;
}

const char* parseLayoutJson(const char* body, RoomLayout& out)
{
  JsonDocument doc;
  if (body == nullptr || deserializeJson(doc, body) != DeserializationError::Ok)
  {
    return "Invalid JSON";
  }
  RoomLayout layout;
  int32_t heading = 0;
  if (!readInt(doc["width"], layout.widthMm) || !readInt(doc["depth"], layout.depthMm) ||
      !readInt(doc["sensorX"], layout.sensorXMm) || !readInt(doc["sensorY"], layout.sensorYMm) ||
      !readInt(doc["heading"], heading) || !doc["mirrorX"].is<bool>())
  {
    return "Room and mounting values are missing or not whole numbers";
  }
  if (heading < 0 || heading > 359)
  {
    return "Heading must be between 0 and 359 degrees";
  }
  layout.headingDeg = static_cast<int16_t>(heading);
  layout.mirrorX = doc["mirrorX"].as<bool>();

  JsonArrayConst zones = doc["zones"].as<JsonArrayConst>();
  if (zones.isNull() || zones.size() > kMaxZones)
  {
    return "Up to four zones are supported";
  }
  size_t i = 0;
  for (JsonVariantConst item : zones)
  {
    Zone& zone = layout.zones[i++];
    zone.enabled = item["enabled"] | false;
    const char* name = item["name"] | "";
    if (strlen(name) >= sizeof(zone.name))
    {
      return "Zone names are limited to 24 characters";
    }
    copyName(zone.name, sizeof(zone.name), name);
    const bool complete = readInt(item["x"], zone.x) && readInt(item["y"], zone.y) &&
                          readInt(item["width"], zone.width) && readInt(item["depth"], zone.depth);
    if (zone.enabled && !complete)
    {
      return "Zone positions and sizes must be whole numbers";
    }
  }

  const char* error = validateLayout(layout);
  if (error == nullptr) out = layout;
  return error;
}

std::string eventsJson(const EventLog& log)
{
  JsonDocument doc;
  JsonArray list = doc["events"].to<JsonArray>();
  for (size_t i = 0; i < log.size(); i++)
  {
    JsonObject item = list.add<JsonObject>();
    item["uptimeS"] = log.at(i).uptimeMs / 1000;
    item["text"] = log.at(i).text;
  }
  std::string out;
  serializeJson(doc, out);
  return out;
}
}  // namespace room
