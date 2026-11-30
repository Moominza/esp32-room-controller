#pragma once

// Non-blocking command transaction:
//   enable configuration -> requested operations -> end configuration
// Each step waits for the matching ACK, with a timeout and one retry for the
// enable/end steps. The only commands that change a sensor are the
// engineering-mode and tracking-mode selections.

#include "Ld2410Protocol.h"

namespace ld2410
{
enum class Operation : uint8_t
{
  ReadFirmware,
  ReadParameters,
  ReadResolution,
  EngineeringOn,
  EngineeringOff,
  ReadTrackingMode,
  SetSingleTarget,
  SetMultiTarget,
  ReadZoneFilter,
  ReadMac
};

constexpr size_t kMaxOperations = 5;

struct SessionReport
{
  bool enteredConfig = false;
  bool exitedConfig = false;
  size_t operationCount = 0;
  Operation operations[kMaxOperations] = {};
  bool succeeded[kMaxOperations] = {};
  Outcome outcomes[kMaxOperations] = {};

  // Outcome of one operation, NotRun if it was not part of this transaction.
  Outcome outcomeOf(Operation operation) const;

  bool allSucceeded() const;
};

class Session
{
public:
  using WriteFn = void (*)(const uint8_t* data, size_t length, void* context);

  // gapMs: pause between receiving a reply and sending the next command. Real
  // sensors can ignore a command that follows a reply immediately.
  Session(WriteFn write, void* context, uint32_t ackTimeoutMs = 500, uint32_t gapMs = 0)
      : write_(write), context_(context), ackTimeoutMs_(ackTimeoutMs), gapMs_(gapMs)
  {
  }

  // Returns false if a transaction is already running or the list is invalid.
  bool start(const Operation* operations, size_t count, uint32_t nowMs);
  void onAck(const Ack& ack, uint32_t nowMs);
  void update(uint32_t nowMs);

  bool busy() const { return step_ != Step::Idle; }
  // Returns true once after each completed transaction.
  bool takeReport(SessionReport& out);

  const FirmwareInfo& firmware() const { return firmware_; }
  const Parameters& parameters() const { return parameters_; }
  Resolution resolution() const { return resolution_; }
  TrackingMode trackingMode() const { return trackingMode_; }
  const ZoneFilter& zoneFilter() const { return zoneFilter_; }

private:
  enum class Step : uint8_t
  {
    Idle,
    Enable,
    Run,
    End
  };

  WriteFn write_;
  void* context_;
  uint32_t ackTimeoutMs_;
  uint32_t gapMs_;
  uint32_t sentMs_ = 0;
  uint32_t queuedMs_ = 0;
  bool sendQueued_ = false;
  TrackingMode trackingMode_ = TrackingMode::Unknown;
  ZoneFilter zoneFilter_;
  Step step_ = Step::Idle;
  uint8_t attempt_ = 0;
  size_t index_ = 0;
  bool reportReady_ = false;
  SessionReport report_;
  FirmwareInfo firmware_;
  Parameters parameters_;
  Resolution resolution_ = Resolution::Unknown;

  uint16_t expectedCommand() const;
  void send(uint32_t nowMs);
  void enter(Step step, uint32_t nowMs);
  void finishOperation(Outcome outcome, uint32_t nowMs);
  void finish();
};
}  // namespace ld2410
