// LD2450 tracking frames. The "captured" frames were recorded on 2026-11-30 from
// the module attached to the development board; the tests themselves run on the
// PC. Everything marked "simulated" is hand-built.

#include <unity.h>

#include <vector>

#include "Ld2450.h"

using namespace ld2450;

namespace
{
// Captured from hardware: one target.
const uint8_t kCaptured[kFrameSize] = {
    0xAA, 0xFF, 0x03, 0x00, 0x9D, 0x81, 0xD7, 0x82, 0x00, 0x00, 0x4A, 0x01, 0, 0, 0,
    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0, 0x55, 0xCC};
// Captured from hardware: negative x, moving.
const uint8_t kCapturedMoving[kFrameSize] = {
    0xAA, 0xFF, 0x03, 0x00, 0x75, 0x80, 0xC0, 0x8B, 0x11, 0x80, 0x4A, 0x01, 0, 0, 0,
    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0,    0, 0x55, 0xCC};
// Simulated: three targets, negative values.
const uint8_t kThree[kFrameSize] = {
    0xAA, 0xFF, 0x03, 0x00,
    0x0E, 0x03, 0xB1, 0x86, 0x10, 0x00, 0x68, 0x01,  // x -782, y 1713, speed -16
    0xE8, 0x83, 0xD0, 0x87, 0x00, 0x00, 0x68, 0x01,  // x 1000, y 2000
    0xF4, 0x01, 0xB8, 0x8B, 0x0A, 0x80, 0x68, 0x01,  // x -500, y 3000, speed 10
    0x55, 0xCC};
// Simulated: nothing detected.
const uint8_t kEmpty[kFrameSize] = {0xAA, 0xFF, 0x03, 0x00, 0, 0, 0, 0, 0, 0, 0, 0,    0,   0, 0,
                                    0,    0,    0,    0,    0, 0, 0, 0, 0, 0, 0, 0, 0, 0x55, 0xCC};

int feed(Link& link, const uint8_t* data, size_t length, uint32_t now = 0)
{
  int frames = 0;
  for (size_t i = 0; i < length; i++) frames += link.push(data[i], now) ? 1 : 0;
  return frames;
}
}  // namespace

void setUp() {}
void tearDown() {}

void test_captured_frame_with_one_target()
{
  Frame frame;
  TEST_ASSERT_TRUE(decodeFrame(kCaptured, frame));
  TEST_ASSERT_EQUAL_UINT8(1, frame.targetCount());
  const Target& t = frame.targets[0];
  TEST_ASSERT_EQUAL_INT16(413, t.xMm);
  TEST_ASSERT_EQUAL_INT16(727, t.yMm);
  TEST_ASSERT_EQUAL_INT16(0, t.speedCmS);
  TEST_ASSERT_EQUAL_UINT16(330, t.resolutionMm);
  TEST_ASSERT_EQUAL_UINT16(836, distanceMm(t));
  TEST_ASSERT_FALSE(frame.targets[1].present);
  TEST_ASSERT_TRUE(frame.anyStationary());
  TEST_ASSERT_FALSE(frame.anyMoving());
}

void test_captured_moving_target()
{
  Frame frame;
  TEST_ASSERT_TRUE(decodeFrame(kCapturedMoving, frame));
  TEST_ASSERT_EQUAL_INT16(117, frame.targets[0].xMm);
  TEST_ASSERT_EQUAL_INT16(3008, frame.targets[0].yMm);
  TEST_ASSERT_EQUAL_INT16(17, frame.targets[0].speedCmS);
  TEST_ASSERT_TRUE(frame.anyMoving());
}

void test_three_targets_with_signs()
{
  Frame frame;
  TEST_ASSERT_TRUE(decodeFrame(kThree, frame));
  TEST_ASSERT_EQUAL_UINT8(3, frame.targetCount());
  TEST_ASSERT_EQUAL_INT16(-782, frame.targets[0].xMm);
  TEST_ASSERT_EQUAL_INT16(1713, frame.targets[0].yMm);
  TEST_ASSERT_EQUAL_INT16(-16, frame.targets[0].speedCmS);
  TEST_ASSERT_EQUAL_INT16(1000, frame.targets[1].xMm);
  TEST_ASSERT_EQUAL_INT16(-500, frame.targets[2].xMm);
  TEST_ASSERT_EQUAL_INT16(10, frame.targets[2].speedCmS);
  TEST_ASSERT_TRUE(frame.anyMoving());
  TEST_ASSERT_TRUE(frame.anyStationary());
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 26.6f, angleDegrees(frame.targets[1]));
}

void test_all_three_slots_are_independent()
{
  // Targets in slots 1 and 3 only: a gap must not hide the later slot.
  std::vector<uint8_t> frame(kThree, kThree + kFrameSize);
  for (int i = 12; i < 20; i++) frame[i] = 0;
  Frame decoded;
  TEST_ASSERT_TRUE(decodeFrame(frame.data(), decoded));
  TEST_ASSERT_EQUAL_UINT8(2, decoded.targetCount());
  TEST_ASSERT_TRUE(decoded.targets[0].present);
  TEST_ASSERT_FALSE(decoded.targets[1].present);
  TEST_ASSERT_TRUE(decoded.targets[2].present);
  TEST_ASSERT_FALSE(decoded.slotOccupied(1));
  TEST_ASSERT_TRUE(decoded.slotOccupied(2));
  TEST_ASSERT_EQUAL_UINT8_ARRAY(frame.data() + 20, decoded.raw[2], kSlotSize);
}

void test_slot_with_bytes_but_no_position_is_visible()
{
  std::vector<uint8_t> frame(kEmpty, kEmpty + kFrameSize);
  frame[18] = 0x68;  // slot 2 resolution only
  Frame decoded;
  TEST_ASSERT_TRUE(decodeFrame(frame.data(), decoded));
  TEST_ASSERT_EQUAL_UINT8(0, decoded.targetCount());
  TEST_ASSERT_TRUE(decoded.slotOccupied(1));
}

void test_frames_are_counted_by_number_of_targets()
{
  Link link(1000);
  feed(link, kEmpty, kFrameSize);
  feed(link, kCaptured, kFrameSize);
  feed(link, kThree, kFrameSize);
  feed(link, kThree, kFrameSize);
  TEST_ASSERT_EQUAL_UINT32(1, link.framesWithTargets(0));
  TEST_ASSERT_EQUAL_UINT32(1, link.framesWithTargets(1));
  TEST_ASSERT_EQUAL_UINT32(0, link.framesWithTargets(2));
  TEST_ASSERT_EQUAL_UINT32(2, link.framesWithTargets(3));
  TEST_ASSERT_EQUAL_UINT32(0, link.framesWithTargets(4));
  link.resetTargetCounts();
  TEST_ASSERT_EQUAL_UINT32(0, link.framesWithTargets(3));
}

void test_empty_frame_has_no_targets()
{
  Frame frame;
  TEST_ASSERT_TRUE(decodeFrame(kEmpty, frame));
  TEST_ASSERT_EQUAL_UINT8(0, frame.targetCount());
}

void test_resynchronises_after_noise_and_truncation()
{
  Link link(1000);
  const uint8_t noise[] = {0x00, 0xAA, 0xFF, 0x55};
  TEST_ASSERT_EQUAL(0, feed(link, noise, sizeof(noise)));
  TEST_ASSERT_EQUAL(0, feed(link, kCaptured, 17));  // cut off
  int frames = 0;
  for (int i = 0; i < 3; i++) frames += feed(link, kCaptured, kFrameSize);
  TEST_ASSERT_GREATER_OR_EQUAL(2, frames);
  TEST_ASSERT_GREATER_OR_EQUAL(1, link.invalidFrames());
}

void test_bad_tail_is_invalid_and_not_online()
{
  Link link(1000);
  std::vector<uint8_t> bad(kCaptured, kCaptured + kFrameSize);
  bad.back() = 0x00;
  TEST_ASSERT_EQUAL(0, feed(link, bad.data(), bad.size()));
  TEST_ASSERT_EQUAL_UINT32(1, link.invalidFrames());
  TEST_ASSERT_FALSE(link.online());
  TEST_ASSERT_EQUAL(1, feed(link, kCaptured, kFrameSize));
}

void test_random_bytes_give_no_frames()
{
  Link link(1000);
  uint32_t seed = 99;
  int frames = 0;
  for (int i = 0; i < 100000; i++)
  {
    seed = seed * 1103515245u + 12345u;
    frames += link.push(static_cast<uint8_t>(seed >> 16), 0) ? 1 : 0;
  }
  TEST_ASSERT_EQUAL(0, frames);
}

void test_timeout_across_rollover_stays_offline()
{
  Link link(1000);
  const uint32_t start = 0xFFFFFF00u;
  feed(link, kCaptured, kFrameSize, start);
  link.update(start + 999u);
  TEST_ASSERT_TRUE(link.online());
  link.update(start + 1000u);
  TEST_ASSERT_FALSE(link.online());
  link.update(start);
  TEST_ASSERT_FALSE(link.online());
}

int main(int, char**)
{
  UNITY_BEGIN();
  RUN_TEST(test_captured_frame_with_one_target);
  RUN_TEST(test_captured_moving_target);
  RUN_TEST(test_three_targets_with_signs);
  RUN_TEST(test_all_three_slots_are_independent);
  RUN_TEST(test_slot_with_bytes_but_no_position_is_visible);
  RUN_TEST(test_frames_are_counted_by_number_of_targets);
  RUN_TEST(test_empty_frame_has_no_targets);
  RUN_TEST(test_resynchronises_after_noise_and_truncation);
  RUN_TEST(test_bad_tail_is_invalid_and_not_online);
  RUN_TEST(test_random_bytes_give_no_frames);
  RUN_TEST(test_timeout_across_rollover_stays_offline);
  return UNITY_END();
}
