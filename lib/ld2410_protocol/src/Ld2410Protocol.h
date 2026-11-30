#pragma once

// Decoding of frame payloads and encoding of command frames.

#include "Ld2410Types.h"

namespace ld2410
{
// Command words used by this firmware.
constexpr uint16_t kCmdEnableConfig = 0x00FF;
constexpr uint16_t kCmdEndConfig = 0x00FE;
constexpr uint16_t kCmdReadParameters = 0x0061;
constexpr uint16_t kCmdEngineeringOn = 0x0062;
constexpr uint16_t kCmdEngineeringOff = 0x0063;
constexpr uint16_t kCmdReadFirmware = 0x00A0;
constexpr uint16_t kCmdReadResolution = 0x00AB;
// LD2450 only (Hi-Link serial protocol V1.03).
constexpr uint16_t kCmdSingleTarget = 0x0080;
constexpr uint16_t kCmdMultiTarget = 0x0090;
constexpr uint16_t kCmdReadTrackingMode = 0x0091;
constexpr uint16_t kCmdReadMac = 0x00A5;  // value 0x0001
constexpr uint16_t kCmdReadZoneFilter = 0x00C1;

constexpr size_t kMaxCommandFrame = 32;

struct Ack
{
  uint16_t command = 0;  // command word the sensor is answering
  uint16_t status = 0;   // 0 = success
  const uint8_t* data = nullptr;
  size_t length = 0;
};

// Both return false when the payload is malformed.
bool decodeMeasurement(const uint8_t* payload, size_t length, Measurement& out);
bool decodeAck(const uint8_t* payload, size_t length, Ack& out);

bool decodeFirmware(const Ack& ack, FirmwareInfo& out);
bool decodeParameters(const Ack& ack, Parameters& out);
bool decodeResolution(const Ack& ack, Resolution& out);
bool decodeTrackingMode(const Ack& ack, TrackingMode& out);
bool decodeZoneFilter(const Ack& ack, ZoneFilter& out);

// Writes a complete command frame into out. Returns its size, or 0 if it does
// not fit.
size_t buildCommand(uint16_t command, const uint8_t* value, size_t valueLength,
                    uint8_t* out, size_t capacity);
}  // namespace ld2410
