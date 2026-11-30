// Pin configuration checks and serial command parsing (runs on the PC).

#include <unity.h>

#include "ConsoleCommands.h"
#include "PinValidation.h"

using namespace room;

void setUp() {}
void tearDown() {}

namespace
{
PinIssue single(int pin, PinDirection direction, bool optional = false)
{
  const PinAssignment a[] = {{"test", pin, direction, optional}};
  return checkPin(a, 1, 0);
}
}  // namespace

void test_default_pins_are_valid()
{
  const PinAssignment pins[] = {
      {"rx", 16, PinDirection::Input, false},
      {"tx", 17, PinDirection::Output, false},
      {"out", 4, PinDirection::Input, true},
      {"alarm", -1, PinDirection::Output, true},
  };
  for (size_t i = 0; i < 4; i++)
  {
    TEST_ASSERT_TRUE(checkPin(pins, 4, i) == PinIssue::None);
  }
}

void test_unusable_pins_are_reported()
{
  TEST_ASSERT_TRUE(single(-1, PinDirection::Input) == PinIssue::Missing);
  TEST_ASSERT_TRUE(single(40, PinDirection::Input) == PinIssue::DoesNotExist);
  TEST_ASSERT_TRUE(single(24, PinDirection::Input) == PinIssue::DoesNotExist);
  TEST_ASSERT_TRUE(single(7, PinDirection::Input) == PinIssue::FlashPin);
  TEST_ASSERT_TRUE(single(1, PinDirection::Output) == PinIssue::ConsolePin);
  TEST_ASSERT_TRUE(single(34, PinDirection::Output) == PinIssue::InputOnly);
  TEST_ASSERT_TRUE(single(34, PinDirection::Input) == PinIssue::None);
}

void test_esp32_s3_pin_rules()
{
  const auto s3 = [](int pin, PinDirection direction) {
    const PinAssignment a[] = {{"test", pin, direction, false}};
    return checkPin(a, 1, 0, Chip::Esp32S3);
  };
  // The default radar wiring is usable on both chips.
  const PinAssignment pins[] = {{"rx", 16, PinDirection::Input, false},
                                {"tx", 17, PinDirection::Output, false},
                                {"out", 4, PinDirection::Input, true}};
  for (size_t i = 0; i < 3; i++)
  {
    TEST_ASSERT_TRUE(checkPin(pins, 3, i, Chip::Esp32S3) == PinIssue::None);
  }
  TEST_ASSERT_TRUE(s3(24, PinDirection::Input) == PinIssue::DoesNotExist);
  TEST_ASSERT_TRUE(s3(49, PinDirection::Input) == PinIssue::DoesNotExist);
  TEST_ASSERT_TRUE(s3(28, PinDirection::Input) == PinIssue::FlashPin);
  TEST_ASSERT_TRUE(s3(43, PinDirection::Output) == PinIssue::ConsolePin);
  TEST_ASSERT_TRUE(s3(40, PinDirection::Output) == PinIssue::None);  // not input only
  TEST_ASSERT_TRUE(s3(7, PinDirection::Output) == PinIssue::None);   // flash only on ESP32
  TEST_ASSERT_TRUE(s3(46, PinDirection::Input) == PinIssue::StrappingPin);
  TEST_ASSERT_TRUE(s3(19, PinDirection::Input) == PinIssue::UsbPin);
  TEST_ASSERT_TRUE(s3(36, PinDirection::Input) == PinIssue::PsramPin);
  TEST_ASSERT_FALSE(pinIssueIsError(PinIssue::UsbPin));
}

void test_strapping_pin_is_only_a_warning()
{
  TEST_ASSERT_TRUE(single(12, PinDirection::Output) == PinIssue::StrappingPin);
  TEST_ASSERT_FALSE(pinIssueIsError(PinIssue::StrappingPin));
  TEST_ASSERT_TRUE(pinIssueIsError(PinIssue::Duplicate));
}

void test_duplicate_pins_are_reported()
{
  const PinAssignment pins[] = {
      {"rx", 16, PinDirection::Input, false},
      {"tx", 16, PinDirection::Output, false},
  };
  TEST_ASSERT_TRUE(checkPin(pins, 2, 0) == PinIssue::Duplicate);
  TEST_ASSERT_TRUE(checkPin(pins, 2, 1) == PinIssue::Duplicate);
}

void test_commands_are_parsed()
{
  TEST_ASSERT_TRUE(parseCommand("HELP") == Command::Help);
  TEST_ASSERT_TRUE(parseCommand("status") == Command::Status);
  TEST_ASSERT_TRUE(parseCommand("  Radar  ") == Command::Radar);
  TEST_ASSERT_TRUE(parseCommand("config") == Command::Config);
  TEST_ASSERT_TRUE(parseCommand("engineering   on") == Command::EngineeringOn);
  TEST_ASSERT_TRUE(parseCommand("ENGINEERING OFF") == Command::EngineeringOff);
  TEST_ASSERT_TRUE(parseCommand("gates") == Command::Gates);
  TEST_ASSERT_TRUE(parseCommand("raw") == Command::Raw);
  TEST_ASSERT_TRUE(parseCommand("sensor") == Command::Sensor);
  TEST_ASSERT_TRUE(parseCommand("Sensor ld2450") == Command::SensorLd2450);
  TEST_ASSERT_TRUE(parseCommand("SENSOR LD2410C") == Command::SensorLd2410c);
  TEST_ASSERT_TRUE(parseCommand("zones") == Command::Zones);
  TEST_ASSERT_TRUE(parseCommand("track single") == Command::TrackSingle);
  TEST_ASSERT_TRUE(parseCommand("TRACK  MULTI") == Command::TrackMulti);
  TEST_ASSERT_TRUE(parseCommand("track status") == Command::TrackStatus);
  TEST_ASSERT_TRUE(parseCommand("TRACK") == Command::Unknown);
  TEST_ASSERT_TRUE(parseCommand("key") == Command::Key);
  TEST_ASSERT_TRUE(parseCommand("wifi") == Command::Wifi);
  TEST_ASSERT_TRUE(parseCommand("mqtt") == Command::Mqtt);
  TEST_ASSERT_TRUE(parseCommand("restart") == Command::Restart);
  TEST_ASSERT_TRUE(parseCommand("   ") == Command::Empty);
  TEST_ASSERT_TRUE(parseCommand("restart now") == Command::Unknown);
  TEST_ASSERT_TRUE(parseCommand("ENGINEERING") == Command::Unknown);
}

void test_line_buffer_handles_crlf_and_backspace()
{
  LineBuffer buffer;
  int lines = 0;
  for (const char* p = "GATEX\bS\r\n"; *p; p++)
  {
    if (buffer.push(*p)) lines++;
  }
  TEST_ASSERT_EQUAL(1, lines);
  TEST_ASSERT_EQUAL_STRING("GATES", buffer.line());
}

void test_over_long_line_is_dropped_whole()
{
  LineBuffer buffer;
  bool complete = false;
  for (int i = 0; i < 200; i++)
  {
    complete |= buffer.push('A');
  }
  complete |= buffer.push('\n');
  TEST_ASSERT_FALSE(complete);
  for (const char* p = "HELP"; *p; p++) buffer.push(*p);
  TEST_ASSERT_TRUE(buffer.push('\n'));
  TEST_ASSERT_EQUAL_STRING("HELP", buffer.line());
}

int main(int, char**)
{
  UNITY_BEGIN();
  RUN_TEST(test_default_pins_are_valid);
  RUN_TEST(test_unusable_pins_are_reported);
  RUN_TEST(test_esp32_s3_pin_rules);
  RUN_TEST(test_strapping_pin_is_only_a_warning);
  RUN_TEST(test_duplicate_pins_are_reported);
  RUN_TEST(test_commands_are_parsed);
  RUN_TEST(test_line_buffer_handles_crlf_and_backspace);
  RUN_TEST(test_over_long_line_is_dropped_whole);
  return UNITY_END();
}
