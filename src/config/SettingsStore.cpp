#include "SettingsStore.h"

#include <Preferences.h>
#include <esp_system.h>

#include <initializer_list>

#include "ApiJson.h"
#include "SettingsValidation.h"

namespace room
{
namespace
{
constexpr const char* kWifiSpace = "wifi";
constexpr const char* kRoomSpace = "room";

// isKey() first: getString() logs an error for a missing key.
template <size_t N>
void readText(Preferences& prefs, const char* key, char (&out)[N])
{
  if (prefs.isKey(key))
  {
    const String value = prefs.getString(key, "");
    strlcpy(out, value.c_str(), N);
  }
}

bool writeText(Preferences& prefs, const char* key, const char* value)
{
  prefs.putString(key, value);
  return prefs.getString(key, "\x01") == value;
}
}  // namespace

namespace settings
{
void prepare()
{
  for (const char* space : {kWifiSpace, kRoomSpace})
  {
    Preferences prefs;
    prefs.begin(space, false);
    prefs.end();
  }
}

ld2410::TrackingMode loadTrackingPreference()
{
  Preferences prefs;
  if (!prefs.begin(kRoomSpace, true)) return ld2410::TrackingMode::Unknown;
  const uint8_t value = prefs.getUChar("tracking", 0);
  prefs.end();
  if (value > static_cast<uint8_t>(ld2410::TrackingMode::Multi))
  {
    return ld2410::TrackingMode::Unknown;
  }
  return static_cast<ld2410::TrackingMode>(value);
}

void saveTrackingPreference(ld2410::TrackingMode mode)
{
  Preferences prefs;
  if (!prefs.begin(kRoomSpace, false)) return;
  const uint8_t value = static_cast<uint8_t>(mode);
  if (prefs.getUChar("tracking", 0) != value) prefs.putUChar("tracking", value);
  prefs.end();
}

void loadDevice(DeviceSettings& out)
{
  out = DeviceSettings();
  Preferences prefs;
  if (!prefs.begin(kRoomSpace, true)) return;
  DeviceSettings stored;
  readText(prefs, "device", stored.deviceName);
  readText(prefs, "sensor", stored.sensorName);
  readText(prefs, "roomName", stored.roomName);
  const uint8_t model = prefs.getUChar("model", static_cast<uint8_t>(out.model));
  prefs.end();

  if (validName(stored.deviceName)) strlcpy(out.deviceName, stored.deviceName, kNameSize);
  if (validName(stored.sensorName)) strlcpy(out.sensorName, stored.sensorName, kNameSize);
  if (validName(stored.roomName)) strlcpy(out.roomName, stored.roomName, kNameSize);
  const SensorModel candidate = static_cast<SensorModel>(model);
  if (isLocalUartModel(candidate)) out.model = candidate;
}

bool saveDevice(const DeviceSettings& value)
{
  Preferences prefs;
  if (!prefs.begin(kRoomSpace, false)) return false;
  bool ok = writeText(prefs, "device", value.deviceName);
  ok &= writeText(prefs, "sensor", value.sensorName);
  ok &= writeText(prefs, "roomName", value.roomName);
  prefs.putUChar("model", static_cast<uint8_t>(value.model));
  ok &= prefs.getUChar("model", 0xFF) == static_cast<uint8_t>(value.model);
  prefs.end();
  return ok;
}

void loadWifi(WifiCredentials& out)
{
  out = WifiCredentials();
  Preferences prefs;
  if (!prefs.begin(kWifiSpace, true)) return;
  readText(prefs, "ssid", out.ssid);
  readText(prefs, "pass", out.password);
  readText(prefs, "bssid", out.bssid);
  out.channel = prefs.getInt("channel", 0);
  out.useBssid = prefs.getBool("useBssid", false);
  out.verified = prefs.getBool("verified", false);
  prefs.end();
}

bool saveWifi(const WifiCredentials& value)
{
  Preferences prefs;
  if (!prefs.begin(kWifiSpace, false)) return false;
  bool ok = writeText(prefs, "ssid", value.ssid);
  ok &= writeText(prefs, "pass", value.password);
  ok &= writeText(prefs, "bssid", value.bssid);
  prefs.putInt("channel", value.channel);
  prefs.putBool("useBssid", value.useBssid);
  prefs.putBool("verified", false);
  ok &= prefs.getInt("channel", -1) == value.channel;
  ok &= prefs.getBool("useBssid", !value.useBssid) == value.useBssid;
  prefs.end();
  return ok;
}

void forgetWifi()
{
  Preferences prefs;
  if (!prefs.begin(kWifiSpace, false)) return;
  prefs.clear();
  prefs.end();
}

void loadLayout(RoomLayout& out)
{
  out = RoomLayout();
  Preferences prefs;
  if (!prefs.begin(kRoomSpace, true)) return;
  if (prefs.isKey("layout"))
  {
    // Invalid stored data leaves the defaults in place.
    parseLayoutJson(prefs.getString("layout", "").c_str(), out);
  }
  prefs.end();
}

bool saveLayout(const RoomLayout& value)
{
  Preferences prefs;
  if (!prefs.begin(kRoomSpace, false)) return false;
  const std::string json = layoutJson(value, 0);
  const bool ok = writeText(prefs, "layout", json.c_str());
  prefs.end();
  return ok;
}

void markWifiVerified()
{
  Preferences prefs;
  if (!prefs.begin(kWifiSpace, false)) return;
  prefs.putBool("verified", true);
  prefs.end();
}

bool readSetupKey(char (&out)[kSetupKeySize])
{
  out[0] = '\0';
  Preferences prefs;
  if (!prefs.begin(kRoomSpace, true)) return false;
  readText(prefs, "key", out);
  prefs.end();
  return strlen(out) == kSetupKeySize - 1;
}

void ensureSetupKey(char (&out)[kSetupKeySize])
{
  if (readSetupKey(out)) return;
  // No 0/O, 1/l/I. 32 symbols, so the modulo is unbiased.
  static const char kAlphabet[] = "abcdefghjkmnpqrstuvwxyz23456789X";
  static_assert(sizeof(kAlphabet) - 1 == 32, "alphabet size");
  for (size_t i = 0; i < kSetupKeySize - 1; i++)
  {
    out[i] = kAlphabet[esp_random() % 32];
  }
  out[kSetupKeySize - 1] = '\0';
  Preferences prefs;
  if (!prefs.begin(kRoomSpace, false)) return;
  prefs.putString("key", out);
  prefs.end();
}
}  // namespace settings
}  // namespace room
