// Sensor model, room transform, zones, layout and status JSON (runs on the PC
// with made-up values).

#include <ArduinoJson.h>
#include <string.h>
#include <unity.h>

#include <string>

#include "ApiJson.h"
#include "SettingsValidation.h"

using namespace room;

namespace
{
SensorState tracking(int x, int y, int speed = 0)
{
  SensorState s;
  strcpy(s.info.id, "abc-uart2");
  strcpy(s.info.name, "Radar \"1\"");
  strcpy(s.info.room, "Hall");
  s.info.model = SensorModel::Ld2450;
  s.comm = CommStatus::Online;
  s.ld2450.targets[0].present = true;
  s.ld2450.targets[0].xMm = x;
  s.ld2450.targets[0].yMm = y;
  s.ld2450.targets[0].speedCmS = speed;
  return s;
}

RoomLayout withZone()
{
  RoomLayout layout;  // 4 x 5 m, sensor top centre facing down
  layout.zones[0].enabled = true;
  strcpy(layout.zones[0].name, "Desk");
  layout.zones[0].x = 2000;
  layout.zones[0].y = 1000;
  layout.zones[0].width = 1000;
  layout.zones[0].depth = 1000;
  return layout;
}

JsonDocument status(const SensorState& sensor, const RoomLayout& layout)
{
  const std::string text =
      statusJson(DeviceStatus(), NetworkStatus(), &sensor, 1, layout, 1, 5000);
  JsonDocument doc;
  TEST_ASSERT_TRUE(deserializeJson(doc, text) == DeserializationError::Ok);
  return doc;
}
}  // namespace

void setUp() {}
void tearDown() {}

void test_offline_sensor_is_unavailable_never_clear()
{
  SensorState s = tracking(0, 1000);
  TEST_ASSERT_TRUE(s.presence() == Presence::Occupied);
  s.comm = CommStatus::Offline;
  TEST_ASSERT_TRUE(s.presence() == Presence::Unavailable);
  TEST_ASSERT_FALSE(s.moving());
  s.comm = CommStatus::NeverSeen;
  s.ld2450 = ld2450::Frame();
  TEST_ASSERT_TRUE(s.presence() == Presence::Unavailable);
  s.comm = CommStatus::Online;
  TEST_ASSERT_TRUE(s.presence() == Presence::Clear);
}

void test_presence_of_an_ld2410_uses_its_target_state()
{
  SensorState s;
  s.info.model = SensorModel::Ld2410c;
  s.comm = CommStatus::Online;
  TEST_ASSERT_TRUE(s.presence() == Presence::Clear);
  s.ld2410.targetState = ld2410::kStateStationary;
  TEST_ASSERT_TRUE(s.presence() == Presence::Occupied);
  TEST_ASSERT_TRUE(s.stationary());
}

void test_models_expose_only_their_capabilities()
{
  TEST_ASSERT_TRUE(capabilitiesOf(SensorModel::Ld2450).tracking);
  TEST_ASSERT_FALSE(capabilitiesOf(SensorModel::Ld2450).distanceGates);
  TEST_ASSERT_TRUE(capabilitiesOf(SensorModel::Ld2410c).distanceGates);
  TEST_ASSERT_FALSE(capabilitiesOf(SensorModel::Ld2410b).tracking);
  SensorModel model;
  TEST_ASSERT_TRUE(parseModel("ld2410c", model));
  TEST_ASSERT_TRUE(model == SensorModel::Ld2410c);
  TEST_ASSERT_FALSE(parseModel("LD2420", model));
  TEST_ASSERT_FALSE(isLocalUartModel(SensorModel::Ld2410b));
}

void test_transform_for_each_wall()
{
  RoomLayout layout;
  // sensor-relative: 500 lateral, 1000 forward
  Point p = toRoom(layout, 500, 1000);
  TEST_ASSERT_EQUAL(2500, p.x);
  TEST_ASSERT_EQUAL(1000, p.y);
  layout.sensorXMm = 4000;
  layout.sensorYMm = 2500;
  layout.headingDeg = 90;  // right wall, facing left
  p = toRoom(layout, 500, 1000);
  TEST_ASSERT_EQUAL(3000, p.x);
  TEST_ASSERT_EQUAL(3000, p.y);
  layout.headingDeg = 180;  // facing up
  p = toRoom(layout, 500, 1000);
  TEST_ASSERT_EQUAL(3500, p.x);
  TEST_ASSERT_EQUAL(1500, p.y);
  layout.headingDeg = 270;  // facing right
  p = toRoom(layout, 500, 1000);
  TEST_ASSERT_EQUAL(5000, p.x);
  TEST_ASSERT_EQUAL(2000, p.y);
  TEST_ASSERT_FALSE(insideRoom(layout, p));
}

void test_mirror_flips_only_the_lateral_axis()
{
  RoomLayout layout;
  layout.mirrorX = true;
  const Point p = toRoom(layout, 500, 1000);
  TEST_ASSERT_EQUAL(1500, p.x);
  TEST_ASSERT_EQUAL(1000, p.y);
}

void test_zone_presence()
{
  const RoomLayout layout = withZone();
  TEST_ASSERT_TRUE(zonePresence(layout, 0, tracking(500, 1500)) == Presence::Occupied);
  TEST_ASSERT_TRUE(zonePresence(layout, 0, tracking(0, 1000)) == Presence::Occupied);  // edge
  TEST_ASSERT_TRUE(zonePresence(layout, 0, tracking(-500, 1500)) == Presence::Clear);
  TEST_ASSERT_TRUE(zonePresence(layout, 1, tracking(500, 1500)) == Presence::Unavailable);
  SensorState offline = tracking(500, 1500);
  offline.comm = CommStatus::Offline;
  TEST_ASSERT_TRUE(zonePresence(layout, 0, offline) == Presence::Unavailable);
  SensorState gates = tracking(500, 1500);
  gates.info.model = SensorModel::Ld2410c;
  TEST_ASSERT_TRUE(zonePresence(layout, 0, gates) == Presence::Unavailable);
}

void test_layout_validation()
{
  TEST_ASSERT_NULL(validateLayout(withZone()));
  RoomLayout bad = withZone();
  bad.widthMm = 100;
  TEST_ASSERT_NOT_NULL(validateLayout(bad));
  bad = withZone();
  bad.sensorXMm = 4001;
  TEST_ASSERT_NOT_NULL(validateLayout(bad));
  bad = withZone();
  bad.zones[0].width = 2001;  // sticks out of the room
  TEST_ASSERT_NOT_NULL(validateLayout(bad));
  bad = withZone();
  bad.zones[0].x = 2147483000;  // must not overflow
  TEST_ASSERT_NOT_NULL(validateLayout(bad));
  bad = withZone();
  bad.zones[0].name[0] = '\0';
  TEST_ASSERT_NOT_NULL(validateLayout(bad));
  bad.zones[0].enabled = false;  // disabled zones are not checked
  TEST_ASSERT_NULL(validateLayout(bad));
}

void test_layout_json_round_trip_and_rejection()
{
  RoomLayout source = withZone();
  source.headingDeg = 90;
  source.sensorXMm = 4000;
  source.mirrorX = true;
  const std::string text = layoutJson(source, 7);
  RoomLayout parsed;
  TEST_ASSERT_NULL(parseLayoutJson(text.c_str(), parsed));
  TEST_ASSERT_EQUAL(90, parsed.headingDeg);
  TEST_ASSERT_TRUE(parsed.mirrorX);
  TEST_ASSERT_EQUAL_STRING("Desk", parsed.zones[0].name);
  TEST_ASSERT_EQUAL(1000, parsed.zones[0].depth);

  RoomLayout untouched;
  TEST_ASSERT_NOT_NULL(parseLayoutJson("{", untouched));
  TEST_ASSERT_NOT_NULL(parseLayoutJson("{}", untouched));
  TEST_ASSERT_NOT_NULL(parseLayoutJson(
      "{\"width\":4000.5,\"depth\":5000,\"sensorX\":0,\"sensorY\":0,\"heading\":0,"
      "\"mirrorX\":false,\"zones\":[]}",
      untouched));
  TEST_ASSERT_NOT_NULL(parseLayoutJson(
      "{\"width\":4000,\"depth\":5000,\"sensorX\":0,\"sensorY\":0,\"heading\":65896,"
      "\"mirrorX\":false,\"zones\":[]}",
      untouched));
  TEST_ASSERT_NOT_NULL(parseLayoutJson(
      "{\"width\":4000,\"depth\":5000,\"sensorX\":0,\"sensorY\":0,\"heading\":0,"
      "\"mirrorX\":false,\"zones\":[{},{},{},{},{}]}",
      untouched));
  TEST_ASSERT_EQUAL(4000, untouched.widthMm);
  TEST_ASSERT_EQUAL(0, untouched.headingDeg);
}

void test_status_json_for_a_tracking_sensor()
{
  const JsonDocument doc = status(tracking(500, 1500, 12), withZone());
  JsonVariantConst s = doc["sensors"][0];
  TEST_ASSERT_EQUAL_STRING("Radar \"1\"", s["name"]);
  TEST_ASSERT_EQUAL_STRING("occupied", s["presence"]);
  TEST_ASSERT_EQUAL_STRING("UART", s["transport"]);
  TEST_ASSERT_TRUE(s["moving"].as<bool>());
  TEST_ASSERT_EQUAL(1, s["tracking"]["targetCount"].as<int>());
  TEST_ASSERT_EQUAL(2500, s["tracking"]["targets"][0]["roomX"].as<int>());
  TEST_ASSERT_EQUAL(1581, s["tracking"]["targets"][0]["distance"].as<int>());
  TEST_ASSERT_EQUAL_STRING("occupied", s["tracking"]["zones"][0]["presence"]);
  TEST_ASSERT_TRUE(s["gates"].isNull());  // not offered for this model
}

void test_status_json_offline_reports_null_not_empty()
{
  SensorState sensor = tracking(500, 1500, 12);
  sensor.comm = CommStatus::Offline;
  const JsonDocument doc = status(sensor, withZone());
  JsonVariantConst s = doc["sensors"][0];
  TEST_ASSERT_EQUAL_STRING("unavailable", s["presence"]);
  TEST_ASSERT_TRUE(s["moving"].isNull());
  TEST_ASSERT_TRUE(s["tracking"]["targetCount"].isNull());
  TEST_ASSERT_TRUE(s["tracking"]["targets"].isNull());
  TEST_ASSERT_EQUAL_STRING("unavailable", s["tracking"]["zones"][0]["presence"]);
}

void test_status_json_for_an_ld2410()
{
  SensorState sensor;
  sensor.info.model = SensorModel::Ld2410c;
  sensor.comm = CommStatus::Online;
  sensor.ld2410.targetState = ld2410::kStateMoving;
  sensor.ld2410.engineering = true;
  sensor.ld2410.movingGateCount = 9;
  sensor.ld2410.movingGateEnergy[3] = 55;
  sensor.parameters.valid = true;
  sensor.parameters.maxGate = 8;
  sensor.parameters.movingSensitivity[3] = 40;
  const JsonDocument doc = status(sensor, RoomLayout());
  JsonVariantConst s = doc["sensors"][0];
  TEST_ASSERT_EQUAL(55, s["gates"]["measurement"]["movingGates"][3].as<int>());
  TEST_ASSERT_EQUAL(40, s["gates"]["settings"]["movingSensitivity"][3].as<int>());
  TEST_ASSERT_TRUE(s["tracking"].isNull());
}

void test_status_json_has_no_secret_fields()
{
  const SensorState sensor = tracking(0, 1000);
  const std::string text =
      statusJson(DeviceStatus(), NetworkStatus(), &sensor, 1, RoomLayout(), 1, 0);
  for (const char* word : {"pass", "key", "secret"})
  {
    TEST_ASSERT_TRUE(text.find(word) == std::string::npos);
  }
}

void test_event_log_keeps_the_newest_entries()
{
  EventLog log;
  for (int i = 0; i < 45; i++)
  {
    log.add(i * 1000, std::to_string(i).c_str());
  }
  TEST_ASSERT_EQUAL(EventLog::kCapacity, log.size());
  TEST_ASSERT_EQUAL_STRING("5", log.at(0).text);
  TEST_ASSERT_EQUAL_STRING("44", log.at(log.size() - 1).text);
  log.add(0, std::string(200, 'x').c_str());
  TEST_ASSERT_EQUAL(EventLog::kTextSize - 1, strlen(log.at(log.size() - 1).text));
}

void test_name_and_wifi_validation()
{
  TEST_ASSERT_TRUE(validName("Living room"));
  TEST_ASSERT_FALSE(validName(""));
  TEST_ASSERT_FALSE(validName("   "));
  TEST_ASSERT_FALSE(validName("a\nb"));
  TEST_ASSERT_FALSE(validName(std::string(33, 'a').c_str()));
  TEST_ASSERT_TRUE(validSsid("x"));
  TEST_ASSERT_FALSE(validSsid(""));
  TEST_ASSERT_TRUE(validWifiPassword(""));
  TEST_ASSERT_FALSE(validWifiPassword("short"));
  TEST_ASSERT_TRUE(validWifiPassword("12345678"));
  TEST_ASSERT_TRUE(validWifiPassword(std::string(64, 'a').c_str()));
  TEST_ASSERT_FALSE(validWifiPassword(std::string(64, 'z').c_str()));
  uint8_t mac[6];
  TEST_ASSERT_TRUE(parseBssid("aA:bB:00:11:22:fF", mac));
  TEST_ASSERT_EQUAL_HEX8(0xAA, mac[0]);
  TEST_ASSERT_EQUAL_HEX8(0xFF, mac[5]);
  TEST_ASSERT_FALSE(parseBssid("AA-BB-00-11-22-FF", mac));
  TEST_ASSERT_FALSE(parseBssid("AA:BB:00:11:22", mac));
}

int main(int, char**)
{
  UNITY_BEGIN();
  RUN_TEST(test_offline_sensor_is_unavailable_never_clear);
  RUN_TEST(test_presence_of_an_ld2410_uses_its_target_state);
  RUN_TEST(test_models_expose_only_their_capabilities);
  RUN_TEST(test_transform_for_each_wall);
  RUN_TEST(test_mirror_flips_only_the_lateral_axis);
  RUN_TEST(test_zone_presence);
  RUN_TEST(test_layout_validation);
  RUN_TEST(test_layout_json_round_trip_and_rejection);
  RUN_TEST(test_status_json_for_a_tracking_sensor);
  RUN_TEST(test_status_json_offline_reports_null_not_empty);
  RUN_TEST(test_status_json_for_an_ld2410);
  RUN_TEST(test_status_json_has_no_secret_fields);
  RUN_TEST(test_event_log_keeps_the_newest_entries);
  RUN_TEST(test_name_and_wifi_validation);
  return UNITY_END();
}
