#pragma once

// Persistent settings in NVS. Each call opens its own Preferences handle, so
// the functions may be used from either task.
//
// The "wifi" namespace and its keys match the Barista Controller.

#include <Arduino.h>

#include "RoomLayout.h"
#include "SensorModel.h"

namespace room
{
struct DeviceSettings
{
  char deviceName[kNameSize] = "Room Controller";
  char sensorName[kNameSize] = "Radar 1";
  char roomName[kNameSize] = "Room";
  SensorModel model = SensorModel::Ld2450;
};

struct WifiCredentials
{
  char ssid[33] = "";
  char password[65] = "";
  char bssid[18] = "";
  int32_t channel = 0;
  bool useBssid = false;
  bool verified = false;  // has connected successfully since it was saved

  bool present() const { return ssid[0] != '\0'; }
};

constexpr size_t kSetupKeySize = 13;  // 12 characters + terminator

namespace settings
{
// Creates missing namespaces, so that later read-only opens succeed.
void prepare();

// LD2450 tracking mode chosen by the user, re-applied after a restart.
// Unknown means none was chosen: the sensor is then left as it is.
ld2410::TrackingMode loadTrackingPreference();
void saveTrackingPreference(ld2410::TrackingMode mode);

void loadDevice(DeviceSettings& out);
bool saveDevice(const DeviceSettings& value);

void loadWifi(WifiCredentials& out);
// Reads the values back and returns false if they do not match.
bool saveWifi(const WifiCredentials& value);
void forgetWifi();
// Records that the stored network has been joined successfully.
void markWifiVerified();

void loadLayout(RoomLayout& out);
bool saveLayout(const RoomLayout& value);

// Per-device key used for the setup access point and the web "admin" login.
// Returns false if none has been generated yet.
bool readSetupKey(char (&out)[kSetupKeySize]);
// Generates and stores the key if necessary. Call only after the radio is on,
// so that the random generator has a hardware entropy source.
void ensureSetupKey(char (&out)[kSetupKeySize]);
}  // namespace settings
}  // namespace room
