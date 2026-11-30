// Wi-Fi connection and setup access point decisions (runs on the PC).

#include <unity.h>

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
  RUN_TEST(test_works_across_millis_rollover);
  return UNITY_END();
}
