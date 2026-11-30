#pragma once

// Central hardware configuration. Override any ROOM_* macro with a -D build
// flag (see platformio_override.example.ini) instead of editing modules.

#include <stddef.h>
#include <stdint.h>

// ESP32 GPIO that receives data from the radar (connect to LD2410C TX).
#ifndef ROOM_RADAR_RX_PIN
#define ROOM_RADAR_RX_PIN 16
#endif

// ESP32 GPIO that sends commands to the radar (connect to LD2410C RX).
#ifndef ROOM_RADAR_TX_PIN
#define ROOM_RADAR_TX_PIN 17
#endif

// LD2410C OUT pin. Set to -1 if it is not connected.
#ifndef ROOM_RADAR_OUT_PIN
#define ROOM_RADAR_OUT_PIN 4
#endif

// Reserved for the future alarm interface. Disabled (-1) until the electrical
// interface and failure behaviour have been validated. Nothing drives it yet.
#ifndef ROOM_ALARM_OUTPUT_PIN
#define ROOM_ALARM_OUTPUT_PIN -1
#endif

// Password of the first-time setup hotspot (8 to 63 characters). Deliberately
// simple; the web "admin" password is a separate per-device key.
#ifndef ROOM_SETUP_AP_PASSWORD
#define ROOM_SETUP_AP_PASSWORD "12345678"
#endif

namespace board
{
constexpr const char* kSetupApPassword = ROOM_SETUP_AP_PASSWORD;
static_assert(sizeof(ROOM_SETUP_AP_PASSWORD) >= 9, "the setup password needs 8 characters");
constexpr int kRadarRxPin = ROOM_RADAR_RX_PIN;
constexpr int kRadarTxPin = ROOM_RADAR_TX_PIN;
constexpr int kRadarOutPin = ROOM_RADAR_OUT_PIN;
constexpr int kAlarmOutputPin = ROOM_ALARM_OUTPUT_PIN;

constexpr uint8_t kRadarUartNumber = 2;
constexpr uint32_t kRadarBaud = 256000;  // 8 data bits, no parity, 1 stop bit
constexpr size_t kRadarRxBufferBytes = 1024;

constexpr uint32_t kConsoleBaud = 115200;

// Radar is reported offline when no valid data frame arrives for this long.
constexpr uint32_t kRadarTimeoutMs = 1500;
}  // namespace board
