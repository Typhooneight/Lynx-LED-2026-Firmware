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

// ESP8266 Arduino WiFiClientSecure is BearSSL-backed.
WiFiClientSecure g_tls;

// Ace Host uses public Let’s Encrypt. ESP8266 RAM is tight for a full trust
// store; setInsecure() is the v1 default. Prefer fingerprint / CertStore later.
bool g_insecureTls = true;

constexpr uint16_t kHttpTimeoutMs = 12000;
constexpr uint16_t kTlsRxBuf = 2048;
constexpr uint16_t kTlsTxBuf = 512;

String apiBase() {
  String base;
  nvs::getApiBase(base);
  if (base.length() == 0) {
    base = LYNX_DEFAULT_API_BASE;
  }
  while (base.endsWith("/")) {
    base.remove(base.length() - 1);
  }
  // Accept accidental ".../lynxdevices/api" (or legacy .../lynx_led/api) in secrets.
  if (base.endsWith("/api")) {
    base.remove(base.length() - 4);
  }
  // Path cutover: /lynx_led → /lynxdevices (Ace Host 308; ESP HTTPClient does not follow).
  base.replace(F("/lynx_led"), F("/lynxdevices"));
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

void applyAuth(HTTPClient& http, const String& deviceId, const String& token, bool withJsonBody) {
  http.addHeader(F("Authorization"), String(F("Bearer ")) + token);
  http.addHeader(F("X-Device-Id"), deviceId);
  http.addHeader(F("X-Device-Token"), token);  // PHP fallback if Bearer fails
  if (withJsonBody) {
    http.addHeader(F("Content-Type"), F("application/json"));
  }
  http.addHeader(F("Connection"), F("close"));
}

uint64_t nowMs() {
  // Informational only — Ace Host uses server time for TTL.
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
  JsonArray groups = doc["colour_groups"].to<JsonArray>();
  lighting::appendColourGroups(groups);
  if (heartbeat) {
    doc["heartbeat"] = true;
  }
  String out;
  serializeJson(doc, out);
  return out;
}

void resetTls() {
  g_tls.stop();
  g_tls.setBufferSizes(kTlsRxBuf, kTlsTxBuf);
  if (g_insecureTls) {
    g_tls.setInsecure();
  }
}

bool beginRequest(HTTPClient& http, const String& url) {
  resetTls();
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  if (!http.begin(g_tls, url)) {
    Serial.printf("[http] begin failed url=%s\n", url.c_str());
    return false;
  }
  return true;
}

void endRequest(HTTPClient& http) {
  http.end();
  g_tls.stop();
}

bool isSuccess(int code) {
  return code == 200 || code == 204;
}

}  // namespace

bool begin() {
  resetTls();
  Serial.printf("[http] Ace Host client ready (BearSSL insecure=%d)\n", g_insecureTls ? 1 : 0);
  Serial.printf("[http] api_base=%s\n", apiBase().c_str());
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
  if (!beginRequest(http, url)) {
    return false;
  }
  applyAuth(http, deviceId, token, true);
  Serial.printf("[http] POST %s (%u bytes) heartbeat=%d\n", url.c_str(), (unsigned)body.length(),
                heartbeat ? 1 : 0);
  const int code = http.POST(body);
  if (!isSuccess(code)) {
    Serial.printf("[http] state → %d err=%s\n", code, http.errorToString(code).c_str());
  } else {
    Serial.printf("[http] state → %d\n", code);
  }
  endRequest(http);
  return isSuccess(code);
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
  if (!beginRequest(http, url)) {
    return false;
  }
  applyAuth(http, deviceId, token, false);
  const int code = http.GET();
  if (code == 204) {
    endRequest(http);
    return true;  // no command
  }
  if (code != 200) {
    Serial.printf("[http] cmd poll → %d err=%s\n", code, http.errorToString(code).c_str());
    endRequest(http);
    return false;
  }

  const String payload = http.getString();
  endRequest(http);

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
  if (!beginRequest(http, url)) {
    return false;
  }
  applyAuth(http, deviceId, token, true);
  const int code = http.POST(body);
  Serial.printf("[http] ack id=%s result=%s → %d\n", commandId.c_str(), result, code);
  endRequest(http);
  return isSuccess(code);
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
  if (!beginRequest(http, url)) {
    return false;
  }
  applyAuth(http, deviceId, token, true);
  const int code = http.POST(body);
  Serial.printf("[http] lwt reason=%s → %d\n", reason ? reason : "shutdown", code);
  endRequest(http);
  return isSuccess(code);
}

}  // namespace http_api
}  // namespace lynx
