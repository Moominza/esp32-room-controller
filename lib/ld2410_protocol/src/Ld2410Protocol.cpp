#include "Ld2410Protocol.h"

#include <string.h>

namespace ld2410
{
namespace
{
constexpr uint8_t kTypeEngineering = 0x01;
constexpr uint8_t kTypeBasic = 0x02;
constexpr uint8_t kDataStart = 0xAA;
constexpr uint8_t kDataEnd = 0x55;
constexpr size_t kBasicPayload = 13;

uint16_t read16(const uint8_t* p)
{
  return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t read32(const uint8_t* p)
{
  return static_cast<uint32_t>(read16(p)) | (static_cast<uint32_t>(read16(p + 2)) << 16);
}
}  // namespace

// Data payload:
//   type, 0xAA, state, moving distance(2), moving energy,
//   stationary distance(2), stationary energy, detection distance(2),
//   [engineering: max moving gate N, max stationary gate M,
//    N+1 moving energies, M+1 stationary energies, optional light + OUT],
//   0x55, 0x00
bool decodeMeasurement(const uint8_t* p, size_t length, Measurement& out)
{
  if (p == nullptr || length < kBasicPayload)
  {
    return false;
  }
  const uint8_t type = p[0];
  if (type != kTypeEngineering && type != kTypeBasic)
  {
    return false;
  }
  if (p[1] != kDataStart || p[length - 2] != kDataEnd || p[length - 1] != 0x00)
  {
    return false;
  }
  if (type == kTypeBasic && length != kBasicPayload)
  {
    return false;
  }

  Measurement m;
  m.targetState = p[2];
  if (m.targetState > 6)
  {
    return false;
  }
  m.movingDistanceCm = read16(p + 3);
  m.movingEnergy = p[5];
  m.stationaryDistanceCm = read16(p + 6);
  m.stationaryEnergy = p[8];
  m.detectionDistanceCm = read16(p + 9);

  if (type == kTypeEngineering)
  {
    const size_t trailer = length - 2;  // index of 0x55
    size_t i = 11;
    if (i + 2 > trailer)
    {
      return false;
    }
    const uint8_t maxMoving = p[i++];
    const uint8_t maxStationary = p[i++];
    if (maxMoving >= kMaxGates || maxStationary >= kMaxGates)
    {
      return false;
    }
    const size_t movingCount = maxMoving + 1u;
    const size_t stationaryCount = maxStationary + 1u;
    if (i + movingCount + stationaryCount > trailer)
    {
      return false;
    }
    m.engineering = true;
    m.movingGateCount = static_cast<uint8_t>(movingCount);
    m.stationaryGateCount = static_cast<uint8_t>(stationaryCount);
    memcpy(m.movingGateEnergy, p + i, movingCount);
    i += movingCount;
    memcpy(m.stationaryGateEnergy, p + i, stationaryCount);
    i += stationaryCount;
    if (i + 2 <= trailer)
    {
      m.hasAuxData = true;
      m.lightLevel = p[i];
      m.outPinState = p[i + 1];
    }
  }

  out = m;
  return true;
}

// ACK payload: command word | 0x0100 (2), status (2), return data
bool decodeAck(const uint8_t* p, size_t length, Ack& out)
{
  if (p == nullptr || length < 4 || p[1] != 0x01)
  {
    return false;
  }
  out.command = p[0];
  out.status = read16(p + 2);
  out.data = p + 4;
  out.length = length - 4;
  return true;
}

bool decodeFirmware(const Ack& ack, FirmwareInfo& out)
{
  if (ack.command != kCmdReadFirmware || ack.status != 0 || ack.length < 8)
  {
    return false;
  }
  out.type = read16(ack.data);
  out.minor = ack.data[2];
  out.major = ack.data[3];
  out.build = read32(ack.data + 4);
  out.valid = true;
  return true;
}

// 0xAA, max gate N, max moving gate, max stationary gate,
// N+1 moving sensitivities, N+1 stationary sensitivities, timeout (2)
bool decodeParameters(const Ack& ack, Parameters& out)
{
  if (ack.command != kCmdReadParameters || ack.status != 0 || ack.length < 4)
  {
    return false;
  }
  const uint8_t* d = ack.data;
  if (d[0] != 0xAA || d[1] >= kMaxGates)
  {
    return false;
  }
  const size_t gates = d[1] + 1u;
  if (ack.length < 4 + 2 * gates + 2 || d[2] > d[1] || d[3] > d[1])
  {
    return false;
  }
  Parameters params;
  params.maxGate = d[1];
  params.maxMovingGate = d[2];
  params.maxStationaryGate = d[3];
  memcpy(params.movingSensitivity, d + 4, gates);
  memcpy(params.stationarySensitivity, d + 4 + gates, gates);
  params.timeoutSeconds = read16(d + 4 + 2 * gates);
  params.valid = true;
  out = params;
  return true;
}

bool decodeResolution(const Ack& ack, Resolution& out)
{
  if (ack.command != kCmdReadResolution || ack.status != 0 || ack.length < 2)
  {
    return false;
  }
  const uint16_t index = read16(ack.data);
  if (index > 1)
  {
    return false;
  }
  out = index == 0 ? Resolution::Cm75 : Resolution::Cm20;
  return true;
}

bool decodeTrackingMode(const Ack& ack, TrackingMode& out)
{
  if (ack.command != kCmdReadTrackingMode || ack.status != 0 || ack.length < 1)
  {
    return false;
  }
  if (ack.data[0] != 1 && ack.data[0] != 2)
  {
    return false;
  }
  out = ack.data[0] == 1 ? TrackingMode::Single : TrackingMode::Multi;
  return true;
}

// type (2), then three regions of x1, y1, x2, y2 as two's complement int16
// (unlike target coordinates, which are sign-magnitude).
bool decodeZoneFilter(const Ack& ack, ZoneFilter& out)
{
  if (ack.command != kCmdReadZoneFilter || ack.status != 0 || ack.length < 26)
  {
    return false;
  }
  ZoneFilter filter;
  filter.type = read16(ack.data);
  if (filter.type > 2)
  {
    return false;
  }
  for (int region = 0; region < 3; region++)
  {
    for (int value = 0; value < 4; value++)
    {
      filter.regions[region][value] =
          static_cast<int16_t>(read16(ack.data + 2 + region * 8 + value * 2));
    }
  }
  filter.valid = true;
  out = filter;
  return true;
}

size_t buildCommand(uint16_t command, const uint8_t* value, size_t valueLength,
                    uint8_t* out, size_t capacity)
{
  const size_t payload = 2 + valueLength;
  const size_t total = payload + 10;
  if (out == nullptr || total > capacity || (valueLength > 0 && value == nullptr))
  {
    return 0;
  }
  const uint8_t header[4] = {0xFD, 0xFC, 0xFB, 0xFA};
  const uint8_t tail[4] = {0x04, 0x03, 0x02, 0x01};
  memcpy(out, header, 4);
  out[4] = static_cast<uint8_t>(payload & 0xFF);
  out[5] = static_cast<uint8_t>(payload >> 8);
  out[6] = static_cast<uint8_t>(command & 0xFF);
  out[7] = static_cast<uint8_t>(command >> 8);
  if (valueLength > 0)
  {
    memcpy(out + 8, value, valueLength);
  }
  memcpy(out + 8 + valueLength, tail, 4);
  return total;
}
}  // namespace ld2410
