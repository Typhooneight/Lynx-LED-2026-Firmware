#include "http_device_api.h"

#include <ArduinoJson.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266WiFi.h>
#include <WiFiClientSecure.h>

#include "config.h"
#include "nvs_store.h"
#include "wifi_manager.h"

namespace lynx {
namespace http_api {
namespace {

WiFiClientSecure g_tls;
bool g_insecure = true;  // Scaffold: setInsecure until CA bundle / fingerprint decided.

String apiBase() {
  String base;
  nvs::getApiBase(base);
  while (base.endsWith("/")) {
    base.remove(base.length() - 1);
  }
  return base;
}

bool identity(String& deviceId, String& token) {
  if (!nvs::getDeviceId(deviceId) || deviceId.length() == 0) {
    return false;
  }
  if (!nvs::getDeviceToken(token) || token.length() == 0) {
    return false;
  }
  return true;
}

void applyAuth(HTTPClient& http, const String& deviceId, const String& token) {
  http.addHeader(F("Authorization"), String(F("Bearer ")) + token);
  http.addHeader(F("X-Device-Id"), deviceId);
  http.addHeader(F("Content-Type"), F("application/json"));
  // Fallback header accepted by PHP if Bearer fails on some clients:
  http.addHeader(F("X-Device-Token"), token);
}

uint64_t nowMs() {
  // Device clock informational; millis since boot is fine for scaffold ts.
  return (uint64_t)millis();
}

String buildStateJson(const LightingSnapshot& snap, bool heartbeat, const String& deviceId) {
  JsonDocument doc;
  doc["v"] = LYNX_API_PAYLOAD_V;
  doc["device_id"] = deviceId;
  doc["ts"] = nowMs();
  doc["online"] = true;
  doc["power_on"] = snap.powerOn;
  doc["master"] = snap.master;
  if (snap.activePreset >= 1 && snap.activePreset <= LYNX_PRESET_COUNT) {
    doc["active_preset"] = snap.activePreset;
  } else {
    doc["active_preset"] = nullptr;
  }
  doc["fade_ms"] = snap.fadeMs;
  JsonArray ch = doc["channels"].to<JsonArray>();
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    ch.add(snap.channels[i]);
  }
  doc["firmware_version"] = LYNX_FIRMWARE_VERSION;
  doc["colour_groups"].to<JsonArray>();
  if (heartbeat) {
    doc["heartbeat"] = true;
  }
  String out;
  serializeJson(doc, out);
  return out;
}

}  // namespace

bool begin() {
  g_tls.setBufferSizes(2048, 512);
  if (g_insecure) {
    // Production: pin CA / fingerprint for typhooneight.com Let’s Encrypt.
    g_tls.setInsecure();
  }
  return true;
}

bool postState(const LightingSnapshot& snap, bool heartbeat) {
  if (!wifi::isConnected()) {
    Serial.println(F("[http] postState skipped — Wi‑Fi down"));
    return false;
  }
  String deviceId;
  String token;
  if (!identity(deviceId, token)) {
    Serial.println(F("[http] postState skipped — missing device_id/token"));
    return false;
  }

  const String url = apiBase() + F("/api/device/state");
  const String body = buildStateJson(snap, heartbeat, deviceId);

  HTTPClient http;
  if (!http.begin(g_tls, url)) {
    Serial.println(F("[http] begin(state) failed"));
    return false;
  }
  applyAuth(http, deviceId, token);
  Serial.printf("[http] POST state (%u bytes) heartbeat=%d\n", (unsigned)body.length(),
                heartbeat ? 1 : 0);
  // Scaffold: attempt request; tolerate offline / 401 until provisioned against live API.
  const int code = http.POST(body);
  http.end();
  Serial.printf("[http] state → %d\n", code);
  return code == 200 || code == 204;
}

bool pollCmd(CmdResult& out, uint16_t waitMs) {
  out.hasCommand = false;
  out.commandId = "";
  out.op = "";
  out.payloadJson = "";

  if (!wifi::isConnected()) {
    return false;
  }
  String deviceId;
  String token;
  if (!identity(deviceId, token)) {
    return false;
  }

  String url = apiBase() + F("/api/device/cmd?wait_ms=");
  url += waitMs;
  url += F("&limit=1");

  HTTPClient http;
  if (!http.begin(g_tls, url)) {
    return false;
  }
  applyAuth(http, deviceId, token);
  const int code = http.GET();
  if (code == 204) {
    http.end();
    return true;  // no command
  }
  if (code != 200) {
    Serial.printf("[http] cmd poll → %d\n", code);
    http.end();
    return false;
  }

  const String payload = http.getString();
  http.end();

  JsonDocument doc;
  const DeserializationError err = deserializeJson(doc, payload);
  if (err) {
    Serial.println(F("[http] cmd JSON parse error"));
    return false;
  }

  JsonArray commands = doc["commands"].as<JsonArray>();
  if (commands.isNull() || commands.size() == 0) {
    return true;
  }
  JsonObject cmd = commands[0];
  out.hasCommand = true;
  out.commandId = cmd["id"].as<String>();
  out.op = cmd["op"].as<String>();
  serializeJson(cmd["payload"], out.payloadJson);
  Serial.printf("[http] cmd id=%s op=%s\n", out.commandId.c_str(), out.op.c_str());
  return true;
}

bool postCmdAck(const String& commandId, const char* result, const char* errorMsg) {
  if (!wifi::isConnected()) {
    return false;
  }
  String deviceId;
  String token;
  if (!identity(deviceId, token)) {
    return false;
  }

  JsonDocument doc;
  doc["v"] = LYNX_API_PAYLOAD_V;
  doc["device_id"] = deviceId;
  JsonArray acks = doc["acks"].to<JsonArray>();
  JsonObject a = acks.add<JsonObject>();
  a["id"] = commandId;
  a["ts"] = nowMs();
  a["result"] = result;
  if (errorMsg) {
    a["error"] = errorMsg;
  } else {
    a["error"] = nullptr;
  }
  String body;
  serializeJson(doc, body);

  HTTPClient http;
  const String url = apiBase() + F("/api/device/cmd/ack");
  if (!http.begin(g_tls, url)) {
    return false;
  }
  applyAuth(http, deviceId, token);
  const int code = http.POST(body);
  http.end();
  return code == 200 || code == 204;
}

bool postLwt(const char* reason) {
  if (!wifi::isConnected()) {
    return false;
  }
  String deviceId;
  String token;
  if (!identity(deviceId, token)) {
    return false;
  }

  JsonDocument doc;
  doc["v"] = LYNX_API_PAYLOAD_V;
  doc["device_id"] = deviceId;
  doc["ts"] = nowMs();
  doc["online"] = false;
  doc["reason"] = reason ? reason : "shutdown";
  String body;
  serializeJson(doc, body);

  HTTPClient http;
  const String url = apiBase() + F("/api/device/lwt");
  if (!http.begin(g_tls, url)) {
    return false;
  }
  applyAuth(http, deviceId, token);
  const int code = http.POST(body);
  http.end();
  Serial.printf("[http] lwt → %d\n", code);
  return code == 200 || code == 204;
}

}  // namespace http_api
}  // namespace lynx
