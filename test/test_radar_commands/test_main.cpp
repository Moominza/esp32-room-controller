// Command encoding, ACK decoding and the command transaction state machine.
// Runs on the PC with SIMULATED sensor replies; no radar involved.

#include <string.h>
#include <unity.h>

#include <vector>

#include "../support/SimulatedFrames.h"
#include "Ld2410Link.h"
#include "Ld2410Session.h"
#include "Ld2410Trace.h"

using namespace ld2410;

namespace
{
std::vector<uint16_t> sent;  // command words written by the session

void capture(const uint8_t* data, size_t length, void*)
{
  TEST_ASSERT_TRUE(length >= 12);
  sent.push_back(static_cast<uint16_t>(data[6] | (data[7] << 8)));
}

void reply(Link& link, Session& session, const uint8_t* data, size_t length, uint32_t now)
{
  for (size_t i = 0; i < length; i++)
  {
    link.push(data[i]);
    while (link.next(now) == LinkEvent::Ack)
    {
      session.onAck(link.ack(), now);
    }
  }
}

#define REPLY(frame, now) reply(link, session, frame, sizeof(frame), now)

const Operation kReadAll[] = {Operation::ReadFirmware, Operation::ReadParameters,
                              Operation::ReadResolution};
}  // namespace

void setUp()
{
  sent.clear();
}
void tearDown() {}

void test_enable_command_bytes()
{
  const uint8_t value[] = {0x01, 0x00};
  const uint8_t expected[] = {0xFD, 0xFC, 0xFB, 0xFA, 0x04, 0x00, 0xFF, 0x00,
                              0x01, 0x00, 0x04, 0x03, 0x02, 0x01};
  uint8_t out[kMaxCommandFrame];
  const size_t n = buildCommand(kCmdEnableConfig, value, sizeof(value), out, sizeof(out));
  TEST_ASSERT_EQUAL(sizeof(expected), n);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, out, n);
}

void test_command_that_does_not_fit_is_refused()
{
  uint8_t out[8];
  TEST_ASSERT_EQUAL(0, buildCommand(kCmdEndConfig, nullptr, 0, out, sizeof(out)));
}

void test_full_read_transaction()
{
  Link link(1000);
  Session session(capture, nullptr);
  TEST_ASSERT_TRUE(session.start(kReadAll, 3, 0));
  TEST_ASSERT_FALSE(session.start(kReadAll, 3, 0));  // busy
  REPLY(sim::kEnableConfigAck, 10);
  REPLY(sim::kFirmwareAck, 20);
  REPLY(sim::kParametersAck, 30);
  REPLY(sim::kResolutionAck, 40);
  REPLY(sim::kEndConfigAck, 50);

  SessionReport report;
  TEST_ASSERT_TRUE(session.takeReport(report));
  TEST_ASSERT_FALSE(session.takeReport(report));
  TEST_ASSERT_TRUE(report.allSucceeded());
  TEST_ASSERT_FALSE(session.busy());

  const std::vector<uint16_t> expected = {0xFF, 0xA0, 0x61, 0xAB, 0xFE};
  TEST_ASSERT_EQUAL(expected.size(), sent.size());
  TEST_ASSERT_EQUAL_UINT16_ARRAY(expected.data(), sent.data(), expected.size());

  const FirmwareInfo& fw = session.firmware();
  TEST_ASSERT_TRUE(fw.valid);
  TEST_ASSERT_EQUAL_UINT8(1, fw.major);
  TEST_ASSERT_EQUAL_UINT8(7, fw.minor);
  TEST_ASSERT_EQUAL_HEX32(0x22091615, fw.build);

  const Parameters& p = session.parameters();
  TEST_ASSERT_TRUE(p.valid);
  TEST_ASSERT_EQUAL_UINT8(8, p.maxMovingGate);
  TEST_ASSERT_EQUAL_UINT8(6, p.maxStationaryGate);
  TEST_ASSERT_EQUAL_UINT8(40, p.movingSensitivity[2]);
  TEST_ASSERT_EQUAL_UINT8(20, p.stationarySensitivity[8]);
  TEST_ASSERT_EQUAL_UINT16(5, p.timeoutSeconds);
  TEST_ASSERT_TRUE(session.resolution() == Resolution::Cm75);
}

void test_unrelated_ack_is_ignored()
{
  Link link(1000);
  Session session(capture, nullptr);
  session.start(kReadAll, 1, 0);
  REPLY(sim::kFirmwareAck, 5);  // arrives before the enable ACK
  TEST_ASSERT_EQUAL(1, sent.size());
  TEST_ASSERT_FALSE(session.firmware().valid);
}

void test_silent_sensor_retries_then_tries_to_leave_config_mode()
{
  Session session(capture, nullptr, 500);
  session.start(kReadAll, 3, 0);
  for (uint32_t now = 0; now <= 3000; now += 100)
  {
    session.update(now);
  }
  const std::vector<uint16_t> expected = {0xFF, 0xFF, 0xFE, 0xFE};
  TEST_ASSERT_EQUAL(expected.size(), sent.size());
  TEST_ASSERT_EQUAL_UINT16_ARRAY(expected.data(), sent.data(), expected.size());
  SessionReport report;
  TEST_ASSERT_TRUE(session.takeReport(report));
  TEST_ASSERT_FALSE(report.enteredConfig);
  TEST_ASSERT_FALSE(report.exitedConfig);
  TEST_ASSERT_FALSE(report.allSucceeded());
}

void test_failed_operation_continues_with_the_next()
{
  Link link(1000);
  Session session(capture, nullptr, 500);
  session.start(kReadAll, 3, 0);
  REPLY(sim::kEnableConfigAck, 10);
  session.update(510);  // firmware reply never arrives
  REPLY(sim::kParametersAck, 520);
  uint8_t refused[sizeof(sim::kResolutionAck)];
  for (size_t i = 0; i < sizeof(refused); i++) refused[i] = sim::kResolutionAck[i];
  refused[8] = 0x01;  // status = failure
  reply(link, session, refused, sizeof(refused), 530);
  REPLY(sim::kEndConfigAck, 540);

  SessionReport report;
  TEST_ASSERT_TRUE(session.takeReport(report));
  TEST_ASSERT_FALSE(report.succeeded[0]);
  TEST_ASSERT_TRUE(report.succeeded[1]);
  TEST_ASSERT_FALSE(report.succeeded[2]);
  TEST_ASSERT_TRUE(report.exitedConfig);
  TEST_ASSERT_FALSE(session.firmware().valid);
  TEST_ASSERT_TRUE(session.resolution() == Resolution::Unknown);
}

void test_ack_timeout_across_millis_rollover()
{
  Session session(capture, nullptr, 500);
  const uint32_t start = 0xFFFFFFF0u;
  session.start(kReadAll, 1, start);
  session.update(start + 499u);
  TEST_ASSERT_EQUAL(1, sent.size());
  session.update(start + 500u);
  TEST_ASSERT_EQUAL(2, sent.size());
}

void test_gap_delays_the_next_command()
{
  Link link(1000);
  Session session(capture, nullptr, 500, 100);
  session.start(kReadAll, 1, 0);
  TEST_ASSERT_EQUAL(1, sent.size());  // the first command is immediate
  REPLY(sim::kEnableConfigAck, 10);
  session.update(109);
  TEST_ASSERT_EQUAL(1, sent.size());
  REPLY(sim::kFirmwareAck, 109);  // a reply to a command not yet sent is ignored
  TEST_ASSERT_FALSE(session.firmware().valid);
  session.update(110);
  TEST_ASSERT_EQUAL(2, sent.size());
  REPLY(sim::kFirmwareAck, 120);
  session.update(220);
  REPLY(sim::kEndConfigAck, 230);
  SessionReport report;
  TEST_ASSERT_TRUE(session.takeReport(report));
  TEST_ASSERT_TRUE(report.allSucceeded());
}

void test_tracking_mode_reply()
{
  const uint8_t data[] = {0x02, 0x00};
  Ack ack;
  ack.command = kCmdReadTrackingMode;
  ack.data = data;
  ack.length = sizeof(data);
  TrackingMode mode = TrackingMode::Unknown;
  TEST_ASSERT_TRUE(decodeTrackingMode(ack, mode));
  TEST_ASSERT_TRUE(mode == TrackingMode::Multi);
  ack.status = 1;
  TEST_ASSERT_FALSE(decodeTrackingMode(ack, mode));
}

void test_ld2450_command_bytes_match_protocol_v103()
{
  const struct
  {
    Operation operation;
    std::vector<uint8_t> bytes;
  } expected[] = {
      {Operation::SetSingleTarget, {0xFD, 0xFC, 0xFB, 0xFA, 2, 0, 0x80, 0, 4, 3, 2, 1}},
      {Operation::SetMultiTarget, {0xFD, 0xFC, 0xFB, 0xFA, 2, 0, 0x90, 0, 4, 3, 2, 1}},
      {Operation::ReadTrackingMode, {0xFD, 0xFC, 0xFB, 0xFA, 2, 0, 0x91, 0, 4, 3, 2, 1}},
      {Operation::ReadFirmware, {0xFD, 0xFC, 0xFB, 0xFA, 2, 0, 0xA0, 0, 4, 3, 2, 1}},
      {Operation::ReadZoneFilter, {0xFD, 0xFC, 0xFB, 0xFA, 2, 0, 0xC1, 0, 4, 3, 2, 1}},
      {Operation::ReadMac, {0xFD, 0xFC, 0xFB, 0xFA, 4, 0, 0xA5, 0, 1, 0, 4, 3, 2, 1}},
  };
  for (const auto& item : expected)
  {
    static std::vector<uint8_t> last;
    Session session([](const uint8_t* d, size_t n, void*) { last.assign(d, d + n); }, nullptr);
    Link link(1000);
    session.start(&item.operation, 1, 0);
    REPLY(sim::kEnableConfigAck, 1);
    TEST_ASSERT_EQUAL(item.bytes.size(), last.size());
    TEST_ASSERT_EQUAL_UINT8_ARRAY(item.bytes.data(), last.data(), last.size());
  }
}

void test_set_multi_then_read_back()
{
  Link link(1000);
  Session session(capture, nullptr);
  const Operation operations[] = {Operation::SetMultiTarget, Operation::ReadTrackingMode};
  session.start(operations, 2, 0);
  REPLY(sim::kEnableConfigAck, 10);
  REPLY(sim::kDocMultiAck, 20);
  REPLY(sim::kDocModeMultiAck, 30);
  REPLY(sim::kEndConfigAck, 40);
  SessionReport report;
  TEST_ASSERT_TRUE(session.takeReport(report));
  TEST_ASSERT_TRUE(report.outcomeOf(Operation::SetMultiTarget) == Outcome::Ok);
  TEST_ASSERT_TRUE(report.outcomeOf(Operation::ReadTrackingMode) == Outcome::Ok);
  TEST_ASSERT_TRUE(report.outcomeOf(Operation::ReadFirmware) == Outcome::NotRun);
  TEST_ASSERT_TRUE(session.trackingMode() == TrackingMode::Multi);
}

void test_acknowledged_set_without_readback_is_not_a_mode()
{
  Link link(1000);
  Session session(capture, nullptr, 500);
  const Operation operations[] = {Operation::SetSingleTarget, Operation::ReadTrackingMode};
  session.start(operations, 2, 0);
  REPLY(sim::kEnableConfigAck, 10);
  REPLY(sim::kDocSingleAck, 20);
  session.update(520);  // the query is never answered
  REPLY(sim::kEndConfigAck, 530);
  SessionReport report;
  TEST_ASSERT_TRUE(session.takeReport(report));
  TEST_ASSERT_TRUE(report.outcomeOf(Operation::SetSingleTarget) == Outcome::Ok);
  TEST_ASSERT_TRUE(report.outcomeOf(Operation::ReadTrackingMode) == Outcome::NoReply);
  TEST_ASSERT_TRUE(session.trackingMode() == TrackingMode::Unknown);
}

void test_refused_command_is_reported_as_refused()
{
  Link link(1000);
  Session session(capture, nullptr);
  const Operation operation = Operation::SetMultiTarget;
  session.start(&operation, 1, 0);
  REPLY(sim::kEnableConfigAck, 10);
  uint8_t refused[sizeof(sim::kDocMultiAck)];
  memcpy(refused, sim::kDocMultiAck, sizeof(refused));
  refused[8] = 0x01;
  reply(link, session, refused, sizeof(refused), 20);
  REPLY(sim::kEndConfigAck, 30);
  SessionReport report;
  TEST_ASSERT_TRUE(session.takeReport(report));
  TEST_ASSERT_TRUE(report.outcomes[0] == Outcome::Refused);
}

void test_documented_ld2450_replies_decode()
{
  Link link(1000);
  Session session(capture, nullptr);
  const Operation operations[] = {Operation::ReadFirmware, Operation::ReadTrackingMode,
                                  Operation::ReadZoneFilter};
  session.start(operations, 3, 0);
  REPLY(sim::kEnableConfigAck, 10);
  REPLY(sim::kDocFirmwareAck, 20);
  REPLY(sim::kDocModeSingleAck, 30);
  REPLY(sim::kDocZoneAck, 40);
  REPLY(sim::kEndConfigAck, 50);
  SessionReport report;
  TEST_ASSERT_TRUE(session.takeReport(report));
  TEST_ASSERT_TRUE(report.allSucceeded());
  TEST_ASSERT_EQUAL_UINT8(1, session.firmware().major);
  TEST_ASSERT_EQUAL_UINT8(2, session.firmware().minor);
  TEST_ASSERT_EQUAL_HEX32(0x22062416, session.firmware().build);
  TEST_ASSERT_TRUE(session.trackingMode() == TrackingMode::Single);
  const ZoneFilter& filter = session.zoneFilter();
  TEST_ASSERT_TRUE(filter.valid);
  TEST_ASSERT_EQUAL_UINT16(1, filter.type);
  TEST_ASSERT_EQUAL_INT16(1000, filter.regions[0][0]);
  TEST_ASSERT_EQUAL_INT16(-1000, filter.regions[0][2]);
  TEST_ASSERT_EQUAL_INT16(5000, filter.regions[0][3]);
  TEST_ASSERT_EQUAL_INT16(0, filter.regions[2][3]);
}

void test_trace_keeps_commands_and_replies_apart()
{
  Trace trace;
  const uint8_t command[] = {0xFD, 0xFC};
  trace.transmit(5, command, sizeof(command));
  for (int i = 0; i < 100; i++) trace.receive(10 + i, static_cast<uint8_t>(i));
  trace.transmit(200, command, sizeof(command));
  TEST_ASSERT_EQUAL(3, trace.size());
  TEST_ASSERT_TRUE(trace.at(0).transmit);
  TEST_ASSERT_FALSE(trace.at(1).transmit);
  TEST_ASSERT_EQUAL(10, trace.at(1).ms);
  TEST_ASSERT_EQUAL(kTraceBytes, trace.at(1).length);
  TEST_ASSERT_TRUE(trace.at(1).truncated);
  for (int i = 0; i < 40; i++) trace.transmit(300, command, sizeof(command));
  TEST_ASSERT_EQUAL(kTraceEntries, trace.size());
  trace.receive(400, 1);  // no room left: ignored, nothing overwritten
  TEST_ASSERT_TRUE(trace.at(kTraceEntries - 1).transmit);
}

void test_truncated_parameter_reply_is_rejected()
{
  const uint8_t data[] = {0xAA, 0x08, 0x08, 0x08, 50, 50};
  Ack ack;
  ack.command = kCmdReadParameters;
  ack.data = data;
  ack.length = sizeof(data);
  Parameters params;
  TEST_ASSERT_FALSE(decodeParameters(ack, params));
  TEST_ASSERT_FALSE(params.valid);
}

int main(int, char**)
{
  UNITY_BEGIN();
  RUN_TEST(test_enable_command_bytes);
  RUN_TEST(test_command_that_does_not_fit_is_refused);
  RUN_TEST(test_full_read_transaction);
  RUN_TEST(test_unrelated_ack_is_ignored);
  RUN_TEST(test_silent_sensor_retries_then_tries_to_leave_config_mode);
  RUN_TEST(test_failed_operation_continues_with_the_next);
  RUN_TEST(test_ack_timeout_across_millis_rollover);
  RUN_TEST(test_gap_delays_the_next_command);
  RUN_TEST(test_tracking_mode_reply);
  RUN_TEST(test_ld2450_command_bytes_match_protocol_v103);
  RUN_TEST(test_set_multi_then_read_back);
  RUN_TEST(test_acknowledged_set_without_readback_is_not_a_mode);
  RUN_TEST(test_refused_command_is_reported_as_refused);
  RUN_TEST(test_documented_ld2450_replies_decode);
  RUN_TEST(test_trace_keeps_commands_and_replies_apart);
  RUN_TEST(test_truncated_parameter_reply_is_rejected);
  return UNITY_END();
}
