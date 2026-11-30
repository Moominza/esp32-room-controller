#include "SerialConsole.h"

#include <esp_system.h>

#include "BoardConfig.h"
#include "PinValidation.h"
#include "Version.h"

namespace room
{
namespace
{
const char* resetReasonText(esp_reset_reason_t reason)
{
  switch (reason)
  {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_EXT: return "external pin";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "other watchdog";
    case ESP_RST_DEEPSLEEP: return "deep sleep wake";
    case ESP_RST_BROWNOUT: return "brownout";
    default: return "unknown";
  }
}

const char* targetText(const ld2410::Measurement& m)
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
  printPins();
  Serial.println("Type HELP for commands.");
}

void SerialConsole::printPins()
{
  const PinAssignment pins[] = {
      {"Radar UART RX (from radar TX)", board::kRadarRxPin, PinDirection::Input, false},
      {"Radar UART TX (to radar RX)", board::kRadarTxPin, PinDirection::Output, false},
      {"Radar OUT input", board::kRadarOutPin, PinDirection::Input, true},
      {"Alarm output (not driven yet)", board::kAlarmOutputPin, PinDirection::Output, true},
  };
  constexpr size_t count = sizeof(pins) / sizeof(pins[0]);

  Serial.println("GPIO configuration:");
  for (size_t i = 0; i < count; i++)
  {
    const PinIssue issue = checkPin(pins, count, i);
    if (pins[i].pin < 0)
    {
      Serial.printf("  %-32s disabled", pins[i].name);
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

void SerialConsole::update(uint32_t nowMs)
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
      execute(parseCommand(input_.line()), nowMs);
    }
  }
}

void SerialConsole::execute(Command command, uint32_t nowMs)
{
  switch (command)
  {
    case Command::Empty:
      break;
    case Command::Help:
      printHelp();
      break;
    case Command::Status:
      printStatus(nowMs);
      break;
    case Command::Radar:
      printRadar(nowMs);
      break;
    case Command::Config:
      printConfig(nowMs);
      break;
    case Command::EngineeringOn:
    case Command::EngineeringOff:
    {
      const bool enable = command == Command::EngineeringOn;
      if (radar_.setEngineeringMode(enable, nowMs))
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
      printGates();
      break;
    case Command::Raw:
      Serial.println("[radar] capturing received bytes...");
      radar_.startRawCapture(nowMs);
      break;
    case Command::Wifi:
      Serial.println("[wifi] not implemented yet (Milestone 2)");
      break;
    case Command::Mqtt:
      Serial.println("[mqtt] not implemented yet (Milestone 2)");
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

void SerialConsole::printHelp()
{
  Serial.println("Commands:");
  Serial.println("  HELP             this list");
  Serial.println("  STATUS           system and connection status");
  Serial.println("  RADAR            current measurements and UART statistics");
  Serial.println("  CONFIG           pin configuration; re-read radar settings");
  Serial.println("  ENGINEERING ON   report per-gate energies");
  Serial.println("  ENGINEERING OFF  return to basic reporting");
  Serial.println("  GATES            per-gate energies and sensitivities");
  Serial.println("  RAW              hex dump of bytes received from the radar");
  Serial.println("  WIFI             Wi-Fi status (Milestone 2)");
  Serial.println("  MQTT             MQTT status (Milestone 2)");
  Serial.println("  RESTART          restart the ESP32");
}

void SerialConsole::printRaw(const uint8_t* data, size_t length)
{
  Serial.printf("[radar] %u raw bytes:\n", static_cast<unsigned>(length));
  for (size_t i = 0; i < length; i++)
  {
    Serial.printf("%02X%c", data[i], (i % 16 == 15 || i + 1 == length) ? '\n' : ' ');
  }
}

void SerialConsole::printStatus(uint32_t nowMs)
{
  Serial.printf("Firmware: v%s\n", ROOM_FIRMWARE_VERSION);
  // millis() based; wraps after about 49.7 days.
  Serial.printf("Uptime: %lu s\n", static_cast<unsigned long>(nowMs / 1000));
  Serial.printf("Free heap: %lu bytes (minimum %lu)\n",
                static_cast<unsigned long>(ESP.getFreeHeap()),
                static_cast<unsigned long>(ESP.getMinFreeHeap()));
  Serial.printf("Reset reason: %s\n", resetReasonText(esp_reset_reason()));
  Serial.printf("Radar: %s\n", radar_.link().online() ? "online" : "OFFLINE");
  Serial.println("Wi-Fi: not implemented yet");
  Serial.println("MQTT: not implemented yet");
}

void SerialConsole::printRadar(uint32_t nowMs)
{
  const ld2410::Link& link = radar_.link();
  if (link.online())
  {
    const ld2410::Measurement& m = link.measurement();
    Serial.printf("Radar online, last frame %lu ms ago\n",
                  static_cast<unsigned long>(link.ageMs(nowMs)));
    Serial.printf("  Target state:        %s\n", targetText(m));
    Serial.printf("  Moving target:       %u cm, energy %u\n", m.movingDistanceCm, m.movingEnergy);
    Serial.printf("  Stationary target:   %u cm, energy %u\n", m.stationaryDistanceCm,
                  m.stationaryEnergy);
    Serial.printf("  Detection distance:  %u cm\n", m.detectionDistanceCm);
    Serial.printf("  Reporting mode:      %s\n", m.engineering ? "engineering" : "basic");
    if (m.hasAuxData)
    {
      Serial.printf("  Light level:         %u, OUT state in frame: %u\n", m.lightLevel,
                    m.outPinState);
    }
  }
  else
  {
    Serial.println("Radar OFFLINE: measurements unavailable");
    printLinkHint();
  }
  const int out = radar_.outPinLevel();
  if (out < 0)
  {
    Serial.println("  OUT pin:             not configured");
  }
  else
  {
    Serial.printf("  OUT pin (GPIO%d):     %s\n", board::kRadarOutPin, out ? "HIGH" : "LOW");
  }
  Serial.printf(
      "UART: %lu bytes, %lu data frames, %lu ACK frames, %lu invalid frames, %lu discarded bytes\n",
      static_cast<unsigned long>(link.bytesReceived()),
      static_cast<unsigned long>(link.validDataFrames()),
      static_cast<unsigned long>(link.validAckFrames()),
      static_cast<unsigned long>(link.invalidFrames()),
      static_cast<unsigned long>(link.discardedBytes()));
  printRadarInfo();
}

void SerialConsole::printRadarInfo()
{
  const ld2410::FirmwareInfo& fw = radar_.firmware();
  if (fw.valid)
  {
    Serial.printf("Radar firmware: V%u.%02X.%08lX\n", fw.major, fw.minor,
                  static_cast<unsigned long>(fw.build));
  }
  else
  {
    Serial.println("Radar firmware: not read");
  }

  switch (radar_.resolution())
  {
    case ld2410::Resolution::Cm75: Serial.println("Distance resolution: 0.75 m per gate"); break;
    case ld2410::Resolution::Cm20: Serial.println("Distance resolution: 0.20 m per gate"); break;
    case ld2410::Resolution::Unknown: Serial.println("Distance resolution: not read"); break;
  }

  const ld2410::Parameters& p = radar_.parameters();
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

void SerialConsole::printConfig(uint32_t nowMs)
{
  printPins();
  if (radar_.requestInfo(nowMs))
  {
    Serial.println("[radar] reading settings from sensor...");
  }
  else
  {
    Serial.println("[radar] busy with another command, try again");
  }
}

void SerialConsole::printGates()
{
  const ld2410::Link& link = radar_.link();
  if (!link.online())
  {
    Serial.println("Radar OFFLINE: gate data unavailable");
    return;
  }
  const ld2410::Measurement& m = link.measurement();
  if (!m.engineering)
  {
    Serial.println("Gate energies need engineering mode. Send: ENGINEERING ON");
    return;
  }
  const ld2410::Parameters& p = radar_.parameters();
  Serial.println("Gate | moving energy (sens) | stationary energy (sens)");
  for (uint8_t g = 0; g < ld2410::kMaxGates; g++)
  {
    const bool hasMoving = g < m.movingGateCount;
    const bool hasStationary = g < m.stationaryGateCount;
    if (!hasMoving && !hasStationary)
    {
      break;
    }
    Serial.printf("  G%u |", g);
    if (hasMoving)
    {
      Serial.printf("        %3u", m.movingGateEnergy[g]);
    }
    else
    {
      Serial.print("         --");
    }
    if (p.valid && g <= p.maxGate)
    {
      Serial.printf(" (%3u)    |", p.movingSensitivity[g]);
    }
    else
    {
      Serial.print(" ( --)    |");
    }
    if (hasStationary)
    {
      Serial.printf("        %3u", m.stationaryGateEnergy[g]);
    }
    else
    {
      Serial.print("         --");
    }
    if (p.valid && g <= p.maxGate)
    {
      Serial.printf(" (%3u)\n", p.stationarySensitivity[g]);
    }
    else
    {
      Serial.println(" ( --)");
    }
  }
}

void SerialConsole::printLiveLine()
{
  const ld2410::Measurement& m = radar_.link().measurement();
  const int out = radar_.outPinLevel();
  Serial.printf("[radar] %-17s | move %4u cm e%3u | still %4u cm e%3u | detect %4u cm | OUT %s | %s\n",
                targetText(m), m.movingDistanceCm, m.movingEnergy, m.stationaryDistanceCm,
                m.stationaryEnergy, m.detectionDistanceCm, out < 0 ? "n/a" : (out ? "1" : "0"),
                m.engineering ? "eng" : "basic");
}

void SerialConsole::printLinkHint()
{
  const ld2410::Link& link = radar_.link();
  if (link.bytesReceived() == 0)
  {
    Serial.printf("  No bytes received. Check radar 5 V power, GND, and radar TX -> GPIO%d.\n",
                  board::kRadarRxPin);
  }
  else if (!link.everReceived())
  {
    Serial.printf(
        "  %lu bytes but no valid data frame. Check baud rate, wiring and signal quality.\n",
        static_cast<unsigned long>(link.bytesReceived()));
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
                  report.succeeded[i] ? "OK" : "FAILED");
  }
  if (!report.exitedConfig)
  {
    Serial.println("[radar] WARNING: sensor did not confirm leaving configuration mode");
  }
}
}  // namespace room
