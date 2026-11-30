// Wi-Fi connection and setup access point decisions (runs on the PC).

#include <unity.h>

#include <vector>

#include "WifiPolicy.h"

using room::WifiAction;
using room::WifiPolicy;

namespace
{
// Steps time forward and returns how often each action was requested.
struct Counts
{
  int begin = 0;
  int start = 0;
  int stop = 0;
};

Counts run(WifiPolicy& policy, bool creds, bool up, uint8_t clients, uint32_t from, uint32_t ms)
{
  Counts counts;
  for (uint32_t i = 0; i <= ms; i += 100)
  {
    switch (policy.update(creds, up, clients, from + i))
    {
      case WifiAction::BeginStation: counts.begin++; break;
      case WifiAction::StartAccessPoint: counts.start++; break;
      case WifiAction::StopAccessPoint: counts.stop++; break;
      case WifiAction::LookForBetter:
      case WifiAction::None: break;
    }
  }
  return counts;
}
}  // namespace

void setUp() {}
void tearDown() {}

void test_no_credentials_opens_setup_ap_once()
{
  WifiPolicy policy;
  const Counts c = run(policy, false, false, 0, 0, 200000);
  TEST_ASSERT_EQUAL(1, c.start);
  TEST_ASSERT_EQUAL(0, c.begin);
  TEST_ASSERT_TRUE(policy.accessPointOpen());
}

void test_connects_without_opening_the_ap()
{
  WifiPolicy policy;
  TEST_ASSERT_TRUE(policy.update(true, false, 0, 0) == WifiAction::BeginStation);
  const Counts c = run(policy, true, true, 0, 100, 100000);
  TEST_ASSERT_EQUAL(0, c.start);
  TEST_ASSERT_EQUAL(0, c.begin);
}

void test_failure_opens_ap_after_timeout_then_retries_slowly()
{
  WifiPolicy policy;
  Counts c = run(policy, true, false, 0, 0, 19900);
  TEST_ASSERT_EQUAL(1, c.begin);
  TEST_ASSERT_EQUAL(0, c.start);
  c = run(policy, true, false, 0, 20000, 100);
  TEST_ASSERT_EQUAL(1, c.start);
  c = run(policy, true, false, 0, 20200, 119800);  // two retry intervals
  TEST_ASSERT_EQUAL(2, c.begin);
}

void test_no_retry_while_someone_uses_the_ap()
{
  WifiPolicy policy;
  run(policy, true, false, 0, 0, 21000);
  const Counts c = run(policy, true, false, 1, 21100, 300000);
  TEST_ASSERT_EQUAL(0, c.begin);
}

void test_ap_closes_a_while_after_connecting()
{
  WifiPolicy policy;
  run(policy, true, false, 0, 0, 21000);
  Counts c = run(policy, true, true, 0, 30000, 29900);
  TEST_ASSERT_EQUAL(0, c.stop);
  c = run(policy, true, true, 0, 60000, 100);
  TEST_ASSERT_EQUAL(1, c.stop);
  TEST_ASSERT_FALSE(policy.accessPointOpen());
}

void test_lost_link_is_retried_and_ap_reopens()
{
  WifiPolicy policy;
  policy.update(true, false, 0, 0);
  run(policy, true, true, 0, 100, 5000);
  Counts c = run(policy, true, false, 0, 10000, 25000);
  TEST_ASSERT_EQUAL(1, c.start);
  TEST_ASSERT_EQUAL(0, c.begin);  // the Wi-Fi stack reconnects by itself first
  c = run(policy, true, false, 0, 35100, 60000);
  TEST_ASSERT_EQUAL(1, c.begin);
}

// Times at which a look for a better access point is requested.
std::vector<uint32_t> looks(WifiPolicy& policy, int rssi, uint32_t from, uint32_t ms)
{
  std::vector<uint32_t> times;
  for (uint32_t i = 0; i <= ms; i += 100)
  {
    if (policy.update(true, true, 0, from + i, rssi) == WifiAction::LookForBetter)
    {
      times.push_back(i);
    }
  }
  return times;
}

void test_good_or_unknown_signal_never_looks_elsewhere()
{
  WifiPolicy policy;
  policy.update(true, false, 0, 0);
  TEST_ASSERT_EQUAL(0, looks(policy, -55, 100, 600000).size());
  TEST_ASSERT_EQUAL(0, looks(policy, 0, 700000, 600000).size());
  TEST_ASSERT_EQUAL(0, looks(policy, -66, 1400000, 600000).size());  // between the limits
}

void test_weak_signal_looks_with_growing_intervals()
{
  WifiPolicy policy;
  policy.update(true, false, 0, 0);
  const std::vector<uint32_t> t = looks(policy, -81, 100, 500000);
  TEST_ASSERT_EQUAL(4, t.size());
  TEST_ASSERT_EQUAL(15000, t[0]);
  TEST_ASSERT_EQUAL(75000, t[1]);   // 60 s later
  TEST_ASSERT_EQUAL(195000, t[2]);  // 120 s
  TEST_ASSERT_EQUAL(435000, t[3]);  // 240 s
}

void test_good_signal_resets_the_roaming_interval()
{
  WifiPolicy policy;
  policy.update(true, false, 0, 0);
  looks(policy, -81, 100, 200000);
  looks(policy, -55, 200200, 1000);
  const std::vector<uint32_t> t = looks(policy, -81, 202000, 90000);
  TEST_ASSERT_EQUAL(2, t.size());
  TEST_ASSERT_EQUAL(15000, t[0]);
  TEST_ASSERT_EQUAL(75000, t[1]);
}

void test_works_across_millis_rollover()
{
  WifiPolicy policy;
  const uint32_t from = 0xFFFFD8F0u;  // 10 s before the wrap
  const Counts c = run(policy, true, false, 0, from, 25000);
  TEST_ASSERT_EQUAL(1, c.start);
  TEST_ASSERT_EQUAL(1, c.begin);
}

int main(int, char**)
{
  UNITY_BEGIN();
  RUN_TEST(test_no_credentials_opens_setup_ap_once);
  RUN_TEST(test_connects_without_opening_the_ap);
  RUN_TEST(test_failure_opens_ap_after_timeout_then_retries_slowly);
  RUN_TEST(test_no_retry_while_someone_uses_the_ap);
  RUN_TEST(test_ap_closes_a_while_after_connecting);
  RUN_TEST(test_lost_link_is_retried_and_ap_reopens);
  RUN_TEST(test_good_or_unknown_signal_never_looks_elsewhere);
  RUN_TEST(test_weak_signal_looks_with_growing_intervals);
  RUN_TEST(test_good_signal_resets_the_roaming_interval);
  RUN_TEST(test_works_across_millis_rollover);
  return UNITY_END();
}
