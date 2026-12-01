#include <unity.h>
#include <ZoneGateway.h>
using namespace zone_gateway;
void test_startup_and_expiry() {
  std::array<Sensor, 2> sensors{}; Zone<2> zone({3, 100, 0, 0});
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 0) == State::Unavailable);
  sensors[0].sample(State::Clear, 0); sensors[1].sample(State::Clear, 0);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 99) == State::Clear);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 100) == State::Unavailable);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 0) == State::Unavailable);
}
void test_fault_overrides_occupied_and_hold() {
  std::array<Sensor, 2> sensors{}; Zone<2> zone({3, 100, 0, 500});
  sensors[0].sample(State::Occupied, 0); sensors[1].sample(State::Clear, 0);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 0) == State::Occupied);
  sensors[0].sample(State::Clear, 10);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 10) == State::Occupied);
  sensors[1].sample(State::Unavailable, 11);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 11) == State::Unavailable);
}
void test_delay_cancellation_and_hold() {
  std::array<Sensor, 1> sensors{}; Zone<1> zone({1, 1000, 20, 30});
  sensors[0].sample(State::Clear, 0); zone.evaluate(sensors, 0);
  sensors[0].sample(State::Occupied, 1);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 1) == State::Clear);
  sensors[0].sample(State::Clear, 10); zone.evaluate(sensors, 10);
  sensors[0].sample(State::Occupied, 11); zone.evaluate(sensors, 11);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 30) == State::Clear);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 31) == State::Occupied);
  sensors[0].sample(State::Clear, 32); zone.evaluate(sensors, 32);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 61) == State::Occupied);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 62) == State::Clear);
}
void test_recovery_does_not_reuse_detection_timer() {
  std::array<Sensor, 1> sensors{}; Zone<1> zone({1, 100, 20, 0});
  sensors[0].sample(State::Occupied, 0); zone.evaluate(sensors, 0);
  sensors[0].sample(State::Unavailable, 19); zone.evaluate(sensors, 19);
  sensors[0].sample(State::Occupied, 20);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 20) == State::Unavailable);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 39) == State::Unavailable);
  TEST_ASSERT_TRUE(zone.evaluate(sensors, 40) == State::Occupied);
}
void test_invalid_membership_and_independent_zones() {
  std::array<Sensor, 2> sensors{};
  sensors[0].sample(State::Clear, 0); sensors[1].sample(State::Occupied, 0);
  Zone<2> first({1, 100, 0, 0}), second({2, 100, 0, 0});
  Zone<2> empty({0, 100, 0, 0}), invalid({4, 100, 0, 0});
  TEST_ASSERT_TRUE(first.evaluate(sensors, 0) == State::Clear);
  TEST_ASSERT_TRUE(second.evaluate(sensors, 0) == State::Occupied);
  TEST_ASSERT_TRUE(empty.evaluate(sensors, 0) == State::Unavailable);
  TEST_ASSERT_TRUE(invalid.evaluate(sensors, 0) == State::Unavailable);
}
void test_rollover_and_simulated_output() {
  std::array<Sensor, 1> sensors{}; Zone<1> zone({1, 100, 20, 0});
  sensors[0].sample(State::Occupied, 0xfffffff0u);
  SimulatedOutput output;
  output.set(zone.evaluate(sensors, 0xfffffff0u));
  output.set(zone.evaluate(sensors, 4));
  TEST_ASSERT_TRUE(output.state == State::Occupied);
  TEST_ASSERT_EQUAL_UINT32(1, output.transitions);
  output.set(zone.evaluate(sensors, 84));
  TEST_ASSERT_TRUE(output.state == State::Unavailable);
  TEST_ASSERT_EQUAL_UINT32(2, output.transitions);
}
int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_startup_and_expiry);
  RUN_TEST(test_fault_overrides_occupied_and_hold);
  RUN_TEST(test_delay_cancellation_and_hold);
  RUN_TEST(test_recovery_does_not_reuse_detection_timer);
  RUN_TEST(test_invalid_membership_and_independent_zones);
  RUN_TEST(test_rollover_and_simulated_output);
  return UNITY_END();
}
