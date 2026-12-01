#include <unity.h>
#include <GatewayCore.h>

void test_line_and_crlf()
{
  gateway::Line line;
  for (char c : "STATUS\r") if (c) TEST_ASSERT_EQUAL(gateway::Line::Pending, line.feed(c));
  TEST_ASSERT_EQUAL(gateway::Line::Complete, line.feed('\n'));
  TEST_ASSERT_EQUAL_STRING("STATUS", line.text());
}
void test_overflow_never_executes_prefix()
{
  gateway::Line line;
  for (int i = 0; i < 120; ++i) line.feed('A');
  TEST_ASSERT_EQUAL(gateway::Line::TooLong, line.feed('\n'));
  line.reset();
  line.feed('X');
  TEST_ASSERT_EQUAL(gateway::Line::Complete, line.feed('\n'));
  TEST_ASSERT_EQUAL_STRING("X", line.text());
}
void test_control_bytes_rejected()
{
  gateway::Line line;
  line.feed('S'); line.feed(0); line.feed('X');
  TEST_ASSERT_EQUAL(gateway::Line::TooLong, line.feed('\n'));
}
void test_authentication_and_exact_key()
{
  const char* key = "abcdefghijklmnop";
  TEST_ASSERT_EQUAL_STRING("STATUS", gateway::authenticate("abcdefghijklmnop STATUS", key));
  TEST_ASSERT_NULL(gateway::authenticate("abcdefghijklmnoX STATUS", key));
  TEST_ASSERT_NULL(gateway::authenticate("abcdefghijklmno STATUS", key));
  TEST_ASSERT_NULL(gateway::authenticate("abcdefghijklmnopX STATUS", key));
  TEST_ASSERT_NULL(gateway::authenticate("abcdefghijklmnop", key));
  TEST_ASSERT_NULL(gateway::authenticate("abcdefghijklmnop STATUS", ""));
}
void test_key_policy()
{
  TEST_ASSERT_FALSE(gateway::validKey("short"));
  TEST_ASSERT_FALSE(gateway::validKey("abcdefgh ijklmnop"));
  TEST_ASSERT_TRUE(gateway::validKey("01234567890123456789012345678901"));
  TEST_ASSERT_FALSE(gateway::validKey("012345678901234567890123456789012"));
}
void test_crc_known_vector_and_corruption()
{
  const uint8_t value[] = "123456789";
  TEST_ASSERT_EQUAL_HEX16(0x4B37, gateway::crc16(value, 9));
  const uint8_t changed[] = "123456780";
  TEST_ASSERT_NOT_EQUAL(gateway::crc16(value, 9), gateway::crc16(changed, 9));
}
void test_explicit_temporary_short_key_policy()
{
  TEST_ASSERT_FALSE(gateway::validKey("demo"));
  TEST_ASSERT_TRUE(gateway::validKey("demo", 4));
  TEST_ASSERT_FALSE(gateway::validKey("dem", 4));
  TEST_ASSERT_FALSE(gateway::validKey("de mo", 4));
  TEST_ASSERT_FALSE(gateway::validKey("demo", 0));
  TEST_ASSERT_NULL(gateway::authenticate("demo STATUS", "demo"));
  TEST_ASSERT_EQUAL_STRING("STATUS", gateway::authenticate("demo STATUS", "demo", 4));
  TEST_ASSERT_NULL(gateway::authenticate("demX STATUS", "demo", 4));
  TEST_ASSERT_NULL(gateway::authenticate("demoX STATUS", "demo", 4));
}
void test_timeout_rollover()
{
  TEST_ASSERT_FALSE(gateway::expired(0x10, 0xFFFFFFF0, 33));
  TEST_ASSERT_TRUE(gateway::expired(0x11, 0xFFFFFFF0, 33));
}
int main(int, char**)
{
  UNITY_BEGIN();
  RUN_TEST(test_line_and_crlf);
  RUN_TEST(test_overflow_never_executes_prefix);
  RUN_TEST(test_control_bytes_rejected);
  RUN_TEST(test_authentication_and_exact_key);
  RUN_TEST(test_key_policy);
  RUN_TEST(test_crc_known_vector_and_corruption);
  RUN_TEST(test_explicit_temporary_short_key_policy);
  RUN_TEST(test_timeout_rollover);
  return UNITY_END();
}
