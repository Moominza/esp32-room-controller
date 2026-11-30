#include "Ld2410Session.h"

namespace ld2410
{
namespace
{
uint16_t commandFor(Operation operation)
{
  switch (operation)
  {
    case Operation::ReadFirmware: return kCmdReadFirmware;
    case Operation::ReadParameters: return kCmdReadParameters;
    case Operation::ReadResolution: return kCmdReadResolution;
    case Operation::EngineeringOn: return kCmdEngineeringOn;
    case Operation::EngineeringOff: return kCmdEngineeringOff;
    case Operation::ReadTrackingMode: return kCmdReadTrackingMode;
    case Operation::SetSingleTarget: return kCmdSingleTarget;
    case Operation::SetMultiTarget: return kCmdMultiTarget;
    case Operation::ReadZoneFilter: return kCmdReadZoneFilter;
    case Operation::ReadMac: return kCmdReadMac;
  }
  return 0;
}
}  // namespace

Outcome SessionReport::outcomeOf(Operation operation) const
{
  for (size_t i = 0; i < operationCount; i++)
  {
    if (operations[i] == operation) return outcomes[i];
  }
  return Outcome::NotRun;
}

bool SessionReport::allSucceeded() const
{
  if (!enteredConfig || !exitedConfig)
  {
    return false;
  }
  for (size_t i = 0; i < operationCount; i++)
  {
    if (!succeeded[i])
    {
      return false;
    }
  }
  return true;
}

bool Session::start(const Operation* operations, size_t count, uint32_t nowMs)
{
  if (busy() || operations == nullptr || count == 0 || count > kMaxOperations)
  {
    return false;
  }
  report_ = SessionReport();
  report_.operationCount = count;
  for (size_t i = 0; i < count; i++)
  {
    report_.operations[i] = operations[i];
  }
  reportReady_ = false;
  index_ = 0;
  step_ = Step::Enable;
  attempt_ = 0;
  send(nowMs);  // the first command needs no gap
  return true;
}

uint16_t Session::expectedCommand() const
{
  switch (step_)
  {
    case Step::Enable: return kCmdEnableConfig;
    case Step::Run: return commandFor(report_.operations[index_]);
    case Step::End: return kCmdEndConfig;
    case Step::Idle: break;
  }
  return 0;
}

void Session::send(uint32_t nowMs)
{
  // "Enable configuration" and "read MAC" both take the value 0x0001.
  const uint8_t one[2] = {0x01, 0x00};
  const uint16_t command = expectedCommand();
  const bool hasValue = command == kCmdEnableConfig || command == kCmdReadMac;
  uint8_t frame[kMaxCommandFrame];
  const size_t length = buildCommand(command, hasValue ? one : nullptr, hasValue ? sizeof(one) : 0,
                                     frame, sizeof(frame));
  sentMs_ = nowMs;
  sendQueued_ = false;
  if (length > 0 && write_ != nullptr)
  {
    write_(frame, length, context_);
  }
}

void Session::enter(Step step, uint32_t nowMs)
{
  step_ = step;
  attempt_ = 0;
  if (gapMs_ == 0)
  {
    send(nowMs);
  }
  else
  {
    sendQueued_ = true;
    queuedMs_ = nowMs;
  }
}

void Session::finishOperation(Outcome outcome, uint32_t nowMs)
{
  report_.outcomes[index_] = outcome;
  report_.succeeded[index_] = outcome == Outcome::Ok;
  index_++;
  enter(index_ < report_.operationCount ? Step::Run : Step::End, nowMs);
}

void Session::finish()
{
  step_ = Step::Idle;
  reportReady_ = true;
}

void Session::onAck(const Ack& ack, uint32_t nowMs)
{
  if (!busy() || sendQueued_ || ack.command != (expectedCommand() & 0x00FF))
  {
    return;
  }

  const bool ok = ack.status == 0;
  switch (step_)
  {
    case Step::Enable:
      report_.enteredConfig = ok;
      enter(ok ? Step::Run : Step::End, nowMs);
      break;

    case Step::Run:
    {
      bool success = ok;
      switch (report_.operations[index_])
      {
        case Operation::ReadFirmware: success = decodeFirmware(ack, firmware_); break;
        case Operation::ReadParameters: success = decodeParameters(ack, parameters_); break;
        case Operation::ReadResolution: success = decodeResolution(ack, resolution_); break;
        case Operation::EngineeringOn:
        case Operation::EngineeringOff: break;
        case Operation::ReadTrackingMode: success = decodeTrackingMode(ack, trackingMode_); break;
        case Operation::SetSingleTarget:
        case Operation::SetMultiTarget: break;
        case Operation::ReadZoneFilter: success = decodeZoneFilter(ack, zoneFilter_); break;
        case Operation::ReadMac: success = ok && ack.length >= 6; break;
      }
      finishOperation(!ok ? Outcome::Refused : success ? Outcome::Ok : Outcome::BadReply, nowMs);
      break;
    }

    case Step::End:
      report_.exitedConfig = ok;
      finish();
      break;

    case Step::Idle:
      break;
  }
}

void Session::update(uint32_t nowMs)
{
  if (!busy())
  {
    return;
  }
  if (sendQueued_)
  {
    if (nowMs - queuedMs_ >= gapMs_)
    {
      send(nowMs);
    }
    return;
  }
  if (nowMs - sentMs_ < ackTimeoutMs_)
  {
    return;
  }

  if (step_ == Step::Run)
  {
    finishOperation(Outcome::NoReply, nowMs);
    return;
  }

  if (attempt_ == 0)
  {
    attempt_ = 1;
    send(nowMs);
    return;
  }

  if (step_ == Step::Enable)
  {
    // The enable ACK may have been lost: still try to leave configuration mode,
    // otherwise the sensor would stay silent.
    enter(Step::End, nowMs);
  }
  else
  {
    finish();
  }
}

bool Session::takeReport(SessionReport& out)
{
  if (!reportReady_)
  {
    return false;
  }
  reportReady_ = false;
  out = report_;
  return true;
}
}  // namespace ld2410
