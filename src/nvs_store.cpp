#include "nvs_store.h"

#include <EEPROM.h>

#include "config.h"
#include "pins.h"

/**
 * Minimal EEPROM blob for scaffold. Not production crypto; tokens are opaque strings.
 * Layout version bump wipes incompatible data.
 */

namespace lynx {
namespace nvs {
namespace {

constexpr uint16_t kEepromSize = 1024;
constexpr uint8_t kMagic = 0x4C;  // 'L'
constexpr uint8_t kVersion = 1;

struct __attribute__((packed)) Blob {
  uint8_t magic;
  uint8_t version;
  uint8_t ownerBound;
  uint8_t powerOn;
  uint8_t master;
  int8_t activePreset;
  uint16_t fadeMs;
  uint16_t channels[LYNX_PWM_CHANNELS];
  char serial[33];
  char deviceId[40];
  char deviceToken[48];
  char claimSecret[48];
  char wifiSsid[33];
  char wifiPass[65];
  char apiBase[96];
};

Blob g_blob{};
bool g_ready = false;

void clearField(char* dest, size_t n) {
  memset(dest, 0, n);
}

void copyField(char* dest, size_t n, const String& src) {
  clearField(dest, n);
  if (src.length() == 0) {
    return;
  }
  size_t len = src.length();
  if (len >= n) {
    len = n - 1;
  }
  memcpy(dest, src.c_str(), len);
}

String fieldToString(const char* src) {
  return String(src);
}

void defaults(Blob& b) {
  memset(&b, 0, sizeof(b));
  b.magic = kMagic;
  b.version = kVersion;
  b.powerOn = 0;
  b.master = 100;
  b.activePreset = -1;
  b.fadeMs = LYNX_DEFAULT_FADE_MS;
  strncpy(b.apiBase, LYNX_DEFAULT_API_BASE, sizeof(b.apiBase) - 1);
}

bool load() {
  EEPROM.get(0, g_blob);
  if (g_blob.magic != kMagic || g_blob.version != kVersion) {
    defaults(g_blob);
    EEPROM.put(0, g_blob);
    EEPROM.commit();
    return false;
  }
  return true;
}

void persist() {
  EEPROM.put(0, g_blob);
  EEPROM.commit();
}

}  // namespace

bool begin() {
  EEPROM.begin(kEepromSize);
  load();
  g_ready = true;
  return true;
}

void factoryResetKeepIdentity() {
  if (!g_ready) {
    return;
  }
  char serial[33];
  char deviceId[40];
  memcpy(serial, g_blob.serial, sizeof(serial));
  memcpy(deviceId, g_blob.deviceId, sizeof(deviceId));
  defaults(g_blob);
  memcpy(g_blob.serial, serial, sizeof(serial));
  memcpy(g_blob.deviceId, deviceId, sizeof(deviceId));
  persist();
}

bool getSerial(String& out) {
  out = fieldToString(g_blob.serial);
  return out.length() > 0;
}

bool setSerial(const String& serial) {
  copyField(g_blob.serial, sizeof(g_blob.serial), serial);
  persist();
  return true;
}

bool getDeviceId(String& out) {
  out = fieldToString(g_blob.deviceId);
  return out.length() > 0;
}

bool setDeviceId(const String& deviceId) {
  copyField(g_blob.deviceId, sizeof(g_blob.deviceId), deviceId);
  persist();
  return true;
}

bool getDeviceToken(String& out) {
  out = fieldToString(g_blob.deviceToken);
  return out.length() > 0;
}

bool setDeviceToken(const String& token) {
  copyField(g_blob.deviceToken, sizeof(g_blob.deviceToken), token);
  clearField(g_blob.claimSecret, sizeof(g_blob.claimSecret));
  persist();
  return true;
}

void clearDeviceToken() {
  clearField(g_blob.deviceToken, sizeof(g_blob.deviceToken));
  persist();
}

bool getClaimSecret(String& out) {
  out = fieldToString(g_blob.claimSecret);
  return out.length() > 0;
}

bool setClaimSecret(const String& secret) {
  copyField(g_blob.claimSecret, sizeof(g_blob.claimSecret), secret);
  persist();
  return true;
}

void clearClaimSecret() {
  clearField(g_blob.claimSecret, sizeof(g_blob.claimSecret));
  persist();
}

bool getWifiSsid(String& out) {
  out = fieldToString(g_blob.wifiSsid);
  return out.length() > 0;
}

bool getWifiPass(String& out) {
  out = fieldToString(g_blob.wifiPass);
  return out.length() > 0;
}

bool setWifi(const String& ssid, const String& pass) {
  copyField(g_blob.wifiSsid, sizeof(g_blob.wifiSsid), ssid);
  copyField(g_blob.wifiPass, sizeof(g_blob.wifiPass), pass);
  persist();
  return true;
}

void clearWifi() {
  clearField(g_blob.wifiSsid, sizeof(g_blob.wifiSsid));
  clearField(g_blob.wifiPass, sizeof(g_blob.wifiPass));
  persist();
}

bool getApiBase(String& out) {
  out = fieldToString(g_blob.apiBase);
  if (out.length() == 0) {
    out = LYNX_DEFAULT_API_BASE;
  }
  return true;
}

bool setApiBase(const String& base) {
  copyField(g_blob.apiBase, sizeof(g_blob.apiBase), base);
  persist();
  return true;
}

bool getOwnerBound() {
  return g_blob.ownerBound != 0;
}

void setOwnerBound(bool bound) {
  g_blob.ownerBound = bound ? 1 : 0;
  persist();
}

bool loadLastState(uint16_t channels[16], uint8_t& master, bool& powerOn,
                   int8_t& activePreset, uint16_t& fadeMs) {
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    channels[i] = g_blob.channels[i];
  }
  master = g_blob.master;
  powerOn = g_blob.powerOn != 0;
  activePreset = g_blob.activePreset;
  fadeMs = g_blob.fadeMs;
  return true;
}

bool saveLastState(const uint16_t channels[16], uint8_t master, bool powerOn,
                   int8_t activePreset, uint16_t fadeMs) {
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    g_blob.channels[i] = channels[i];
  }
  g_blob.master = master;
  g_blob.powerOn = powerOn ? 1 : 0;
  g_blob.activePreset = activePreset;
  g_blob.fadeMs = fadeMs;
  persist();
  return true;
}

}  // namespace nvs
}  // namespace lynx
