// Command encoding, ACK decoding and the command transaction state machine.
// Runs on the PC with SIMULATED sensor replies; no radar involved.

#include <unity.h>

#include <vector>

#include "../support/SimulatedFrames.h"
#include "Ld2410Link.h"
#include "Ld2410Session.h"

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
  RUN_TEST(test_truncated_parameter_reply_is_rejected);
  return UNITY_END();
}
