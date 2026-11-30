#include "SerialConsole.h"

#include <esp_system.h>

#include "BoardConfig.h"
#include "PinValidation.h"
#include "Version.h"
#include "system/ResetReason.h"

namespace room
{
namespace
{
#if CONFIG_IDF_TARGET_ESP32S3
constexpr Chip kChip = Chip::Esp32S3;
#else
constexpr Chip kChip = Chip::Esp32;
#endif

const char* targetStateText(const ld2410::Measurement& m)
{
  switch (m.targetState)
  {
    case ld2410::kStateNone: return "clear";
    case ld2410::kStateMoving: return "moving";
    case ld2410::kStateStationary: return "stationary";
    case ld2410::kStateBoth: return "moving+stationary";
    default: return "auto-threshold";
  }
}

const char* operationText(ld2410::Operation operation)
{
  switch (operation)
  {
    case ld2410::Operation::ReadFirmware: return "read firmware";
    case ld2410::Operation::ReadParameters: return "read parameters";
    case ld2410::Operation::ReadResolution: return "read resolution";
    case ld2410::Operation::EngineeringOn: return "engineering on";
    case ld2410::Operation::EngineeringOff: return "engineering off";
    case ld2410::Operation::ReadTrackingMode: return "read tracking mode";
    case ld2410::Operation::SetSingleTarget: return "set single-target mode";
    case ld2410::Operation::SetMultiTarget: return "set multi-target mode";
    case ld2410::Operation::ReadZoneFilter: return "read region filtering";
    case ld2410::Operation::ReadMac: return "read MAC address";
  }
  return "?";
}
}  // namespace

void SerialConsole::printBanner()
{
  Serial.println();
  Serial.println("========================================");
  Serial.printf("%s v%s\n", ROOM_FIRMWARE_NAME, ROOM_FIRMWARE_VERSION);
  Serial.printf("Built %s %s\n", __DATE__, __TIME__);
  Serial.println("========================================");
  Serial.printf("Board: %s rev %d, %d cores, %lu MHz\n", ESP.getChipModel(),
                static_cast<int>(ESP.getChipRevision()), static_cast<int>(ESP.getChipCores()),
                static_cast<unsigned long>(ESP.getCpuFreqMHz()));
  const uint64_t mac = ESP.getEfuseMac();
  const uint8_t* b = reinterpret_cast<const uint8_t*>(&mac);
  Serial.printf("MAC: %02X:%02X:%02X:%02X:%02X:%02X\n", b[0], b[1], b[2], b[3], b[4], b[5]);
  Serial.printf("Flash: %lu KB, PSRAM: %lu KB\n",
                static_cast<unsigned long>(ESP.getFlashChipSize() / 1024),
                static_cast<unsigned long>(ESP.getPsramSize() / 1024));
  Serial.printf("Reset reason: %s\n", resetReasonText(esp_reset_reason()));
  Serial.printf("Local sensor type: %s\n", modelName(radar_.model()));
  printPins();
  Serial.println("Type HELP for commands.");
}

void SerialConsole::printPins()
{
  const bool hasOut = capabilitiesOf(radar_.model()).outPin;
  const PinAssignment pins[] = {
      {"Radar UART RX (from radar TX)", board::kRadarRxPin, PinDirection::Input, false},
      {"Radar UART TX (to radar RX)", board::kRadarTxPin, PinDirection::Output, false},
      {"Radar OUT input", hasOut ? board::kRadarOutPin : -1, PinDirection::Input, true},
      {"Alarm output (not driven yet)", board::kAlarmOutputPin, PinDirection::Output, true},
  };
  constexpr size_t count = sizeof(pins) / sizeof(pins[0]);

  Serial.println("GPIO configuration:");
  for (size_t i = 0; i < count; i++)
  {
    const PinIssue issue = checkPin(pins, count, i, kChip);
    if (pins[i].pin < 0)
    {
      Serial.printf("  %-32s not used", pins[i].name);
    }
    else
    {
      Serial.printf("  %-32s GPIO%d", pins[i].name, pins[i].pin);
    }
    if (issue != PinIssue::None)
    {
      Serial.printf("  [%s: %s]", pinIssueIsError(issue) ? "ERROR" : "WARNING", pinIssueText(issue));
    }
    Serial.println();
  }
  Serial.printf("Radar UART%u: %lu baud, 8N1\n", board::kRadarUartNumber,
                static_cast<unsigned long>(board::kRadarBaud));
}

void SerialConsole::update(uint32_t nowMs, const SensorState& sensor)
{
  const uint8_t* raw = nullptr;
  size_t rawLength = 0;
  if (radar_.takeRawCapture(nowMs, raw, rawLength))
  {
    printRaw(raw, rawLength);
  }

  while (Serial.available() > 0)
  {
    if (input_.push(static_cast<char>(Serial.read())))
    {
      execute(parseCommand(input_.line()), nowMs, sensor);
    }
  }
}

void SerialConsole::execute(Command command, uint32_t nowMs, const SensorState& sensor)
{
  switch (command)
  {
    case Command::Empty:
      break;
    case Command::Help:
      printHelp();
      break;
    case Command::Status:
      printStatus(nowMs, sensor);
      break;
    case Command::Radar:
      printRadar(nowMs, sensor);
      break;
    case Command::Config:
      printPins();
      if (radar_.sensor().requestInfo(nowMs))
      {
        Serial.println("[radar] reading information from sensor...");
      }
      else
      {
        Serial.println("[radar] busy with another command, try again");
      }
      break;
    case Command::EngineeringOn:
    case Command::EngineeringOff:
    {
      const bool enable = command == Command::EngineeringOn;
      Ld2410Sensor* ld2410 = radar_.ld2410();
      if (ld2410 == nullptr)
      {
        Serial.println("[radar] engineering mode does not exist on the LD2450");
      }
      else if (ld2410->setEngineeringMode(enable, nowMs))
      {
        Serial.printf("[radar] requesting engineering mode %s\n", enable ? "ON" : "OFF");
      }
      else
      {
        Serial.println("[radar] busy with another command, try again");
      }
      break;
    }
    case Command::Gates:
      printGates(sensor);
      break;
    case Command::TrackSingle:
      requestTracking(RadarRequest::TrackSingle);
      break;
    case Command::TrackMulti:
      requestTracking(RadarRequest::TrackMulti);
      break;
    case Command::TrackStatus:
      requestTracking(RadarRequest::TrackStatus);
      break;
    case Command::Raw:
      Serial.println("[radar] capturing received bytes...");
      radar_.startRawCapture(nowMs);
      break;
    case Command::Sensor:
      Serial.printf("Local sensor type: %s. Change with SENSOR LD2450 or SENSOR LD2410C.\n",
                    modelName(radar_.model()));
      break;
    case Command::SensorLd2450:
      selectSensor(SensorModel::Ld2450);
      break;
    case Command::SensorLd2410c:
      selectSensor(SensorModel::Ld2410c);
      break;
    case Command::Zones:
      printZones(sensor);
      break;
    case Command::Key:
    {
      char key[kSetupKeySize];
      if (settings::readSetupKey(key))
      {
        Serial.printf("Setup key (web \"admin\" password): %s\n", key);
        Serial.printf("Setup hotspot password: %s\n", board::kSetupApPassword);
      }
      else
      {
        Serial.println("The setup key has not been generated yet");
      }
      break;
    }
    case Command::Wifi:
      printWifi();
      break;
    case Command::Mqtt:
      Serial.println("[mqtt] not part of this version");
      break;
    case Command::Restart:
      Serial.println("Restarting...");
      Serial.flush();
      ESP.restart();
      break;
    case Command::Unknown:
      Serial.println("Unknown command. Type HELP.");
      break;
  }
}

void SerialConsole::requestTracking(RadarRequest request)
{
  if (radar_.ld2450() == nullptr)
  {
    Serial.println("Tracking modes exist only on the LD2450");
  }
  else if (shared_.requestRadar(request))
  {
    Serial.println("[radar] tracking command queued");
  }
  else
  {
    Serial.println("[radar] another command is waiting, try again");
  }
}

void SerialConsole::selectSensor(SensorModel model)
{
  if (model == radar_.model())
  {
    Serial.printf("The local sensor type is already %s\n", modelName(model));
    return;
  }
  DeviceSettings device = shared_.device();
  device.model = model;
  if (!settings::saveDevice(device))
  {
    Serial.println("Could not store the sensor type");
    return;
  }
  Serial.printf("Sensor type set to %s, restarting...\n", modelName(model));
  shared_.requestRestart(200);
}

void SerialConsole::printHelp()
{
  Serial.println("Commands:");
  Serial.println("  HELP             this list");
  Serial.println("  STATUS           system and connection status");
  Serial.println("  RADAR            current measurements and UART statistics");
  Serial.println("  CONFIG           pin configuration; re-read sensor information");
  Serial.println("  SENSOR [model]   show or set the sensor type (LD2450, LD2410C)");
  Serial.println("  ZONES            room layout, target positions and zone states (LD2450)");
  Serial.println("  TRACK SINGLE     select single-target tracking and read it back (LD2450)");
  Serial.println("  TRACK MULTI      select multi-target tracking and read it back (LD2450)");
  Serial.println("  TRACK STATUS     query mode, firmware and region filtering (LD2450)");
  Serial.println("  ENGINEERING ON   report per-gate energies (LD2410C)");
  Serial.println("  ENGINEERING OFF  return to basic reporting (LD2410C)");
  Serial.println("  GATES            per-gate energies and sensitivities (LD2410C)");
  Serial.println("  RAW              hex dump of bytes received from the radar");
  Serial.println("  WIFI             Wi-Fi status and dashboard address");
  Serial.println("  KEY              show the web password and hotspot password");
  Serial.println("  MQTT             MQTT status (not part of this version)");
  Serial.println("  RESTART          restart the ESP32");
}

void SerialConsole::printStatus(uint32_t nowMs, const SensorState& sensor)
{
  Serial.printf("Firmware: v%s\n", ROOM_FIRMWARE_VERSION);
  // millis() based; wraps after about 49.7 days.
  Serial.printf("Uptime: %lu s\n", static_cast<unsigned long>(nowMs / 1000));
  Serial.printf("Free heap: %lu bytes (minimum %lu)\n",
                static_cast<unsigned long>(ESP.getFreeHeap()),
                static_cast<unsigned long>(ESP.getMinFreeHeap()));
  Serial.printf("Reset reason: %s\n", resetReasonText(esp_reset_reason()));
  Serial.printf("Sensor: %s \"%s\" in \"%s\": %s, presence %s\n", modelName(sensor.info.model),
                sensor.info.name, sensor.info.room, commName(sensor.comm),
                presenceName(sensor.presence()));
  printWifi();
}

void SerialConsole::printWifi()
{
  const NetworkStatus net = shared_.network();
  Serial.printf("Wi-Fi: %s", net.mode);
  if (net.connected)
  {
    Serial.printf(", %s, %d dBm, http://%s/ or http://%s.local/", net.ssid, net.rssi, net.ip,
                  net.hostname);
  }
  Serial.println();
  if (net.apOpen)
  {
    Serial.printf("Setup network: %s, password %s, http://%s/\n", net.apSsid,
                  board::kSetupApPassword, net.apIp);
  }
}

void SerialConsole::printRadar(uint32_t nowMs, const SensorState& sensor)
{
  if (sensor.online())
  {
    Serial.printf("%s online, last frame %lu ms ago\n", modelName(sensor.info.model),
                  static_cast<unsigned long>(nowMs - sensor.lastUpdateMs));
    if (sensor.info.model == SensorModel::Ld2450)
    {
      Serial.printf("  Targets: %u\n", sensor.ld2450.targetCount());
      for (uint8_t i = 0; i < ld2450::kMaxTargets; i++)
      {
        const ld2450::Target& t = sensor.ld2450.targets[i];
        char hex[3 * ld2450::kSlotSize];
        formatHex(sensor.ld2450.raw[i], ld2450::kSlotSize, hex, sizeof(hex));
        if (!t.present)
        {
          Serial.printf("  slot %u [%s] empty\n", i + 1, hex);
          continue;
        }
        Serial.printf("  slot %u [%s] x %d mm, y %d mm, distance %u mm, speed %d cm/s\n", i + 1,
                      hex, t.xMm, t.yMm, ld2450::distanceMm(t), t.speedCmS);
      }
    }
    else
    {
      const ld2410::Measurement& m = sensor.ld2410;
      Serial.printf("  Target state:        %s\n", targetStateText(m));
      Serial.printf("  Moving target:       %u cm, energy %u\n", m.movingDistanceCm, m.movingEnergy);
      Serial.printf("  Stationary target:   %u cm, energy %u\n", m.stationaryDistanceCm,
                    m.stationaryEnergy);
      Serial.printf("  Detection distance:  %u cm\n", m.detectionDistanceCm);
      Serial.printf("  Reporting mode:      %s\n", m.engineering ? "engineering" : "basic");
    }
  }
  else
  {
    Serial.printf("%s %s: measurements unavailable\n", modelName(sensor.info.model),
                  commName(sensor.comm));
    printLinkHint(sensor);
  }
  if (sensor.outPin >= 0)
  {
    Serial.printf("  OUT pin (GPIO%d):     %s\n", board::kRadarOutPin, sensor.outPin ? "HIGH" : "LOW");
  }
  Serial.printf("UART: %lu bytes, %lu data frames, %lu ACK frames, %lu invalid frames\n",
                static_cast<unsigned long>(sensor.stats.bytes),
                static_cast<unsigned long>(sensor.stats.validFrames),
                static_cast<unsigned long>(sensor.stats.ackFrames),
                static_cast<unsigned long>(sensor.stats.invalidFrames));
  printSensorInfo(sensor);
}

void SerialConsole::printSensorInfo(const SensorState& sensor)
{
  const ld2410::FirmwareInfo& fw = sensor.firmware;
  if (fw.valid)
  {
    Serial.printf("Radar firmware: V%u.%02X.%08lX\n", fw.major, fw.minor,
                  static_cast<unsigned long>(fw.build));
  }
  else
  {
    Serial.println("Radar firmware: not read");
  }

  if (sensor.info.model == SensorModel::Ld2450)
  {
    const TrackingStatus& t = sensor.tracking;
    const auto mode = [](ld2410::TrackingMode value) {
      return value == ld2410::TrackingMode::Single  ? "single target"
             : value == ld2410::TrackingMode::Multi ? "multi-target"
                                                    : "unknown";
    };
    Serial.printf("Tracking mode (read back): %s\n", mode(t.confirmed));
    Serial.printf("  requested: %s, set command: %s, mode query: %s\n", mode(t.requested),
                  outcomeName(t.setOutcome), outcomeName(t.queryOutcome));
    if (t.zoneFilter.valid)
    {
      Serial.printf("Sensor region filtering: type %u (%s)\n", t.zoneFilter.type,
                    t.zoneFilter.type == 0 ? "off" : "ACTIVE");
      for (int r = 0; r < 3; r++)
      {
        const int16_t* v = t.zoneFilter.regions[r];
        Serial.printf("  region %d: (%d,%d) (%d,%d)\n", r + 1, v[0], v[1], v[2], v[3]);
      }
    }
    else
    {
      Serial.printf("Sensor region filtering: unknown (query: %s)\n", outcomeName(t.zoneOutcome));
    }
    Serial.printf("Frames with 0/1/2/3 targets: %lu / %lu / %lu / %lu\n",
                  static_cast<unsigned long>(sensor.framesWithTargets[0]),
                  static_cast<unsigned long>(sensor.framesWithTargets[1]),
                  static_cast<unsigned long>(sensor.framesWithTargets[2]),
                  static_cast<unsigned long>(sensor.framesWithTargets[3]));
    return;
  }

  switch (sensor.resolution)
  {
    case ld2410::Resolution::Cm75: Serial.println("Distance resolution: 0.75 m per gate"); break;
    case ld2410::Resolution::Cm20: Serial.println("Distance resolution: 0.20 m per gate"); break;
    case ld2410::Resolution::Unknown: Serial.println("Distance resolution: not read"); break;
  }
  const ld2410::Parameters& p = sensor.parameters;
  if (!p.valid)
  {
    Serial.println("Radar parameters: not read");
    return;
  }
  Serial.printf("Max gate: moving G%u, stationary G%u (sensor supports G%u)\n", p.maxMovingGate,
                p.maxStationaryGate, p.maxGate);
  Serial.printf("Presence timeout: %u s\n", p.timeoutSeconds);
  Serial.println("Gate sensitivity (moving / stationary):");
  for (uint8_t g = 0; g <= p.maxGate; g++)
  {
    Serial.printf("  G%u: %3u / %3u\n", g, p.movingSensitivity[g], p.stationarySensitivity[g]);
  }
}

void SerialConsole::printGates(const SensorState& sensor)
{
  if (!capabilitiesOf(sensor.info.model).distanceGates)
  {
    Serial.println("The LD2450 has no distance gates");
    return;
  }
  if (!sensor.online())
  {
    Serial.println("Radar unavailable: no gate data");
    return;
  }
  const ld2410::Measurement& m = sensor.ld2410;
  if (!m.engineering)
  {
    Serial.println("Gate energies need engineering mode. Send: ENGINEERING ON");
    return;
  }
  const ld2410::Parameters& p = sensor.parameters;
  Serial.println("Gate  moving energy/sensitivity  stationary energy/sensitivity");
  for (uint8_t g = 0; g < ld2410::kMaxGates; g++)
  {
    if (g >= m.movingGateCount && g >= m.stationaryGateCount) break;
    const bool known = p.valid && g <= p.maxGate;
    Serial.printf("  G%u  %3d / %3d  %3d / %3d\n", g,
                  g < m.movingGateCount ? m.movingGateEnergy[g] : -1,
                  known ? p.movingSensitivity[g] : -1,
                  g < m.stationaryGateCount ? m.stationaryGateEnergy[g] : -1,
                  known ? p.stationarySensitivity[g] : -1);
  }
}

void SerialConsole::printZones(const SensorState& sensor)
{
  if (!capabilitiesOf(sensor.info.model).tracking)
  {
    Serial.println("Zones need a tracking sensor (LD2450)");
    return;
  }
  const RoomLayout layout = shared_.layout();
  Serial.printf("Room %ld x %ld mm; sensor at %ld,%ld heading %d deg%s\n",
                static_cast<long>(layout.widthMm), static_cast<long>(layout.depthMm),
                static_cast<long>(layout.sensorXMm), static_cast<long>(layout.sensorYMm),
                layout.headingDeg, layout.mirrorX ? ", mirrored" : "");
  if (sensor.online())
  {
    for (uint8_t i = 0; i < ld2450::kMaxTargets; i++)
    {
      const ld2450::Target& t = sensor.ld2450.targets[i];
      if (!t.present) continue;
      const Point point = toRoom(layout, t.xMm, t.yMm);
      Serial.printf("  T%u in room: %ld, %ld%s\n", i + 1, static_cast<long>(point.x),
                    static_cast<long>(point.y), insideRoom(layout, point) ? "" : " (outside)");
    }
  }
  bool any = false;
  for (size_t i = 0; i < kMaxZones; i++)
  {
    if (!layout.zones[i].enabled) continue;
    any = true;
    Serial.printf("  Zone \"%s\": %s\n", layout.zones[i].name,
                  presenceName(zonePresence(layout, i, sensor)));
  }
  if (!any) Serial.println("  No zones enabled");
}

void SerialConsole::printLiveLine(const SensorState& sensor)
{
  if (sensor.info.model == SensorModel::Ld2450)
  {
    Serial.printf("[radar] LD2450 targets %u", sensor.ld2450.targetCount());
    for (uint8_t i = 0; i < ld2450::kMaxTargets; i++)
    {
      const ld2450::Target& t = sensor.ld2450.targets[i];
      if (!t.present) continue;
      Serial.printf(" | T%u x %5d y %5d d %5u mm %4d cm/s", i + 1, t.xMm, t.yMm,
                    ld2450::distanceMm(t), t.speedCmS);
    }
    Serial.println();
    return;
  }
  const ld2410::Measurement& m = sensor.ld2410;
  Serial.printf("[radar] %-17s | move %4u cm e%3u | still %4u cm e%3u | detect %4u cm | %s\n",
                targetStateText(m), m.movingDistanceCm, m.movingEnergy, m.stationaryDistanceCm,
                m.stationaryEnergy, m.detectionDistanceCm, m.engineering ? "eng" : "basic");
}

void SerialConsole::printLinkHint(const SensorState& sensor)
{
  if (sensor.stats.bytes == 0)
  {
    Serial.printf("  No bytes received. Check radar 5 V power, GND, and radar TX -> GPIO%d.\n",
                  board::kRadarRxPin);
  }
  else if (sensor.comm == CommStatus::NeverSeen)
  {
    Serial.printf("  %lu bytes but no valid %s frame. Check the sensor type (SENSOR) and wiring.\n",
                  static_cast<unsigned long>(sensor.stats.bytes), modelName(sensor.info.model));
  }
  else
  {
    Serial.println("  Data stopped after earlier valid frames. Check power and connections.");
  }
}

void SerialConsole::printSessionReport(const ld2410::SessionReport& report)
{
  if (!report.enteredConfig)
  {
    Serial.printf("[radar] no reply to configuration request. Check ESP32 GPIO%d -> radar RX.\n",
                  board::kRadarTxPin);
    return;
  }
  for (size_t i = 0; i < report.operationCount; i++)
  {
    Serial.printf("[radar] %s: %s\n", operationText(report.operations[i]),
                  outcomeName(report.outcomes[i]));
  }
  if (!report.exitedConfig)
  {
    Serial.println("[radar] WARNING: sensor did not confirm leaving configuration mode");
  }
}

void SerialConsole::printTrace(const ld2410::Trace& trace)
{
  Serial.println("[radar] command session bytes:");
  for (size_t i = 0; i < trace.size(); i++)
  {
    const ld2410::TraceEntry& entry = trace.at(i);
    char hex[3 * ld2410::kTraceBytes + 1];
    formatHex(entry.data, entry.length, hex, sizeof(hex));
    Serial.printf("  +%5lu ms %s %s%s\n", static_cast<unsigned long>(entry.ms - trace.at(0).ms),
                  entry.transmit ? "TX" : "RX", hex, entry.truncated ? " ..." : "");
  }
}

void SerialConsole::printRaw(const uint8_t* data, size_t length)
{
  Serial.printf("[radar] %u raw bytes:\n", static_cast<unsigned>(length));
  for (size_t i = 0; i < length; i++)
  {
    Serial.printf("%02X%c", data[i], (i % 16 == 15 || i + 1 == length) ? '\n' : ' ');
  }
}
}  // namespace room
