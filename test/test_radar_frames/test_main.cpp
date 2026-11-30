// Frame parsing, invalid frame handling, communication timeout and timer
// rollover. Runs on the PC with SIMULATED frames; no radar involved.

#include <unity.h>

#include <vector>

#include "../support/SimulatedFrames.h"
#include "Ld2410Link.h"

using namespace ld2410;

namespace
{
struct Result
{
  int measurements = 0;
  int acks = 0;
};

Result feed(Link& link, const uint8_t* data, size_t length, uint32_t now = 0)
{
  Result result;
  for (size_t i = 0; i < length; i++)
  {
    link.push(data[i]);
    LinkEvent event;
    while ((event = link.next(now)) != LinkEvent::None)
    {
      if (event == LinkEvent::Measurement) result.measurements++;
      if (event == LinkEvent::Ack) result.acks++;
    }
  }
  return result;
}

std::vector<uint8_t> basicCopy()
{
  return std::vector<uint8_t>(sim::kBasicFrame, sim::kBasicFrame + sizeof(sim::kBasicFrame));
}
}  // namespace

void setUp() {}
void tearDown() {}

void test_basic_frame_is_decoded()
{
  Link link(1000);
  const Result r = feed(link, sim::kBasicFrame, sizeof(sim::kBasicFrame));
  TEST_ASSERT_EQUAL(1, r.measurements);
  const Measurement& m = link.measurement();
  TEST_ASSERT_TRUE(m.moving());
  TEST_ASSERT_TRUE(m.stationary());
  TEST_ASSERT_TRUE(m.presence());
  TEST_ASSERT_FALSE(m.engineering);
  TEST_ASSERT_EQUAL_UINT16(81, m.movingDistanceCm);
  TEST_ASSERT_EQUAL_UINT8(100, m.movingEnergy);
  TEST_ASSERT_EQUAL_UINT16(120, m.stationaryDistanceCm);
  TEST_ASSERT_EQUAL_UINT8(50, m.stationaryEnergy);
  TEST_ASSERT_EQUAL_UINT16(100, m.detectionDistanceCm);
  TEST_ASSERT_EQUAL_UINT8(0, m.movingGateCount);
  TEST_ASSERT_EQUAL_UINT32(0, link.invalidFrames());
}

void test_engineering_frame_has_all_gates()
{
  Link link(1000);
  TEST_ASSERT_EQUAL(1, feed(link, sim::kEngineeringFrame, sizeof(sim::kEngineeringFrame)).measurements);
  const Measurement& m = link.measurement();
  TEST_ASSERT_TRUE(m.engineering);
  TEST_ASSERT_FALSE(m.moving());
  TEST_ASSERT_TRUE(m.stationary());
  TEST_ASSERT_EQUAL_UINT16(300, m.stationaryDistanceCm);
  TEST_ASSERT_EQUAL_UINT8(9, m.movingGateCount);
  TEST_ASSERT_EQUAL_UINT8(9, m.stationaryGateCount);
  for (int g = 0; g < 9; g++)
  {
    TEST_ASSERT_EQUAL_UINT8(10 + g, m.movingGateEnergy[g]);
    TEST_ASSERT_EQUAL_UINT8(20 + g, m.stationaryGateEnergy[g]);
  }
  TEST_ASSERT_TRUE(m.hasAuxData);
  TEST_ASSERT_EQUAL_UINT8(0x7F, m.lightLevel);
  TEST_ASSERT_EQUAL_UINT8(1, m.outPinState);
}

void test_frame_after_noise_is_found()
{
  Link link(1000);
  const uint8_t noise[] = {0x00, 0xF4, 0xF3, 0x12, 0xFD, 0xF4};
  feed(link, noise, sizeof(noise));
  TEST_ASSERT_EQUAL(1, feed(link, sim::kBasicFrame, sizeof(sim::kBasicFrame)).measurements);
  TEST_ASSERT_EQUAL_UINT32(sizeof(noise), link.discardedBytes());
}

void test_bad_tail_is_rejected_and_counted()
{
  Link link(1000);
  std::vector<uint8_t> frame = basicCopy();
  frame.back() = 0x00;
  TEST_ASSERT_EQUAL(0, feed(link, frame.data(), frame.size()).measurements);
  TEST_ASSERT_EQUAL_UINT32(1, link.invalidFrames());
  TEST_ASSERT_FALSE(link.online());
}

void test_oversized_and_zero_length_are_rejected()
{
  Link link(1000);
  const uint8_t huge[] = {0xF4, 0xF3, 0xF2, 0xF1, 0xFF, 0x7F};
  const uint8_t zero[] = {0xF4, 0xF3, 0xF2, 0xF1, 0x00, 0x00};
  feed(link, huge, sizeof(huge));
  feed(link, zero, sizeof(zero));
  TEST_ASSERT_EQUAL_UINT32(2, link.invalidFrames());
  TEST_ASSERT_EQUAL(1, feed(link, sim::kBasicFrame, sizeof(sim::kBasicFrame)).measurements);
}

void test_truncated_frame_does_not_swallow_the_next_one()
{
  Link link(1000);
  feed(link, sim::kBasicFrame, 12);  // cut off mid payload
  int measurements = 0;
  for (int i = 0; i < 2; i++)
  {
    measurements += feed(link, sim::kBasicFrame, sizeof(sim::kBasicFrame)).measurements;
  }
  TEST_ASSERT_EQUAL(2, measurements);
}

void test_corrupt_long_length_recovers_buffered_frames()
{
  Link link(1000);
  const uint8_t corrupt[] = {0xF4, 0xF3, 0xF2, 0xF1, 0x40, 0x00};
  feed(link, corrupt, sizeof(corrupt));
  int measurements = 0;
  for (int i = 0; i < 4; i++)
  {
    measurements += feed(link, sim::kBasicFrame, sizeof(sim::kBasicFrame)).measurements;
  }
  TEST_ASSERT_EQUAL(4, measurements);
  TEST_ASSERT_EQUAL_UINT32(1, link.invalidFrames());
}

void test_bad_payload_markers_are_invalid()
{
  const size_t offsets[] = {6, 7, 8, 17, 18};  // type, 0xAA, state, 0x55, 0x00
  for (size_t offset : offsets)
  {
    Link link(1000);
    std::vector<uint8_t> frame = basicCopy();
    frame[offset] = 0x7E;
    TEST_ASSERT_EQUAL(0, feed(link, frame.data(), frame.size()).measurements);
    TEST_ASSERT_EQUAL_UINT32(1, link.invalidFrames());
  }
}

void test_engineering_gate_count_out_of_range_is_invalid()
{
  Link link(1000);
  std::vector<uint8_t> frame(sim::kEngineeringFrame,
                             sim::kEngineeringFrame + sizeof(sim::kEngineeringFrame));
  frame[17] = 9;  // max moving gate must be <= 8
  TEST_ASSERT_EQUAL(0, feed(link, frame.data(), frame.size()).measurements);
  TEST_ASSERT_EQUAL_UINT32(1, link.invalidFrames());
}

void test_random_bytes_produce_no_measurements()
{
  Link link(1000);
  uint32_t seed = 12345;
  int measurements = 0;
  for (int i = 0; i < 100000; i++)
  {
    seed = seed * 1103515245u + 12345u;
    const uint8_t byte = static_cast<uint8_t>(seed >> 16);
    measurements += feed(link, &byte, 1).measurements;
  }
  TEST_ASSERT_EQUAL(0, measurements);
  TEST_ASSERT_EQUAL(1, feed(link, sim::kBasicFrame, sizeof(sim::kBasicFrame)).measurements);
}

void test_offline_until_first_frame_then_times_out()
{
  Link link(1000);
  link.update(0);
  TEST_ASSERT_FALSE(link.online());
  feed(link, sim::kBasicFrame, sizeof(sim::kBasicFrame), 5000);
  link.update(5999);
  TEST_ASSERT_TRUE(link.online());
  link.update(6000);
  TEST_ASSERT_FALSE(link.online());
  TEST_ASSERT_TRUE(link.everReceived());
  feed(link, sim::kBasicFrame, sizeof(sim::kBasicFrame), 7000);
  TEST_ASSERT_TRUE(link.online());
}

void test_invalid_data_does_not_refresh_the_timeout()
{
  Link link(1000);
  feed(link, sim::kBasicFrame, sizeof(sim::kBasicFrame), 100);
  std::vector<uint8_t> bad = basicCopy();
  bad.back() = 0x00;
  feed(link, bad.data(), bad.size(), 1000);
  feed(link, sim::kEnableConfigAck, sizeof(sim::kEnableConfigAck), 1050);
  link.update(1100);
  TEST_ASSERT_FALSE(link.online());
}

void test_timeout_across_millis_rollover()
{
  Link link(1000);
  const uint32_t start = 0xFFFFFF00u;
  feed(link, sim::kBasicFrame, sizeof(sim::kBasicFrame), start);
  link.update(start + 999u);  // wraps past zero
  TEST_ASSERT_TRUE(link.online());
  link.update(start + 1000u);
  TEST_ASSERT_FALSE(link.online());
}

void test_offline_stays_latched_after_a_full_timer_cycle()
{
  Link link(1000);
  feed(link, sim::kBasicFrame, sizeof(sim::kBasicFrame), 100);
  link.update(2000);
  link.update(100);  // millis() has come round to the old timestamp
  TEST_ASSERT_FALSE(link.online());
}

int main(int, char**)
{
  UNITY_BEGIN();
  RUN_TEST(test_basic_frame_is_decoded);
  RUN_TEST(test_engineering_frame_has_all_gates);
  RUN_TEST(test_frame_after_noise_is_found);
  RUN_TEST(test_bad_tail_is_rejected_and_counted);
  RUN_TEST(test_oversized_and_zero_length_are_rejected);
  RUN_TEST(test_truncated_frame_does_not_swallow_the_next_one);
  RUN_TEST(test_corrupt_long_length_recovers_buffered_frames);
  RUN_TEST(test_bad_payload_markers_are_invalid);
  RUN_TEST(test_engineering_gate_count_out_of_range_is_invalid);
  RUN_TEST(test_random_bytes_produce_no_measurements);
  RUN_TEST(test_offline_until_first_frame_then_times_out);
  RUN_TEST(test_invalid_data_does_not_refresh_the_timeout);
  RUN_TEST(test_timeout_across_millis_rollover);
  RUN_TEST(test_offline_stays_latched_after_a_full_timer_cycle);
  return UNITY_END();
}
