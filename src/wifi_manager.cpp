#include "wifi_manager.h"

#include <ESP8266WiFi.h>

#include "nvs_store.h"

#if defined(LYNX_HAVE_SECRETS)
#include "secrets.h"
#endif

namespace lynx {
namespace wifi {
namespace {

bool g_started = false;

}  // namespace

bool begin() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  g_started = true;
  return true;
}

bool connectFromNvs(uint32_t timeoutMs) {
  if (!g_started) {
    begin();
  }

  String ssid;
  String pass;

#if defined(LYNX_HAVE_SECRETS) && defined(LYNX_DEV_WIFI_SSID)
  ssid = LYNX_DEV_WIFI_SSID;
#if defined(LYNX_DEV_WIFI_PASS)
  pass = LYNX_DEV_WIFI_PASS;
#endif
#else
  if (!nvs::getWifiSsid(ssid) || ssid.length() == 0) {
    Serial.println(F("[wifi] no SSID in NVS — SoftAP provision required"));
    return false;
  }
  nvs::getWifiPass(pass);
#endif

  Serial.printf("[wifi] connecting to %s\n", ssid.c_str());
  WiFi.begin(ssid.c_str(), pass.c_str());

  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
    delay(250);
    yield();
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("[wifi] ok ip=%s\n", WiFi.localIP().toString().c_str());
    return true;
  }

  Serial.println(F("[wifi] connect timeout / failed (stub continues offline)"));
  return false;
}

bool isConnected() {
  return WiFi.status() == WL_CONNECTED;
}

void loop() {
  // Auto-reconnect is enabled; hook SoftAP captive portal here later.
}

String softApSsid(const String& serialOrShortId) {
  String suffix = serialOrShortId;
  if (suffix.length() > 4) {
    suffix = suffix.substring(suffix.length() - 4);
  }
  return String(F("Lynx-")) + suffix;
}

}  // namespace wifi
}  // namespace lynx
