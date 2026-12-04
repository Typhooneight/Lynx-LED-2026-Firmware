#include "wifi_manager.h"

#include <ArduinoJson.h>
#include <DNSServer.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>

#include "config.h"
#include "nvs_store.h"
#include "pins.h"

#if defined(LYNX_HAVE_SECRETS)
#include "secrets.h"
#endif

namespace lynx {
namespace wifi {
namespace {

bool g_started = false;
bool g_softApActive = false;

ESP8266WebServer g_server(80);
DNSServer g_dns;

uint32_t g_flashPressedAtMs = 0;
bool g_resetTriggered = false;
String g_scanOptionsHtml;
uint32_t g_lastScanMs = 0;

constexpr uint32_t kScanRefreshMs = 30000;

bool ledActiveLow() {
  return true;
}

void setStatusLed(bool on) {
  digitalWrite(LYNX_STATUS_LED_PIN, (on ^ ledActiveLow()) ? HIGH : LOW);
}

void signalResetAndRestart() {
  const uint32_t start = millis();
  bool on = false;
  while (millis() - start < LYNX_WIFI_RESET_SIGNAL_MS) {
    on = !on;
    setStatusLed(on);
    delay(80);
    yield();
  }
  setStatusLed(false);
  Serial.println(F("[wifi] Wi‑Fi reset complete — restarting"));
  ESP.restart();
}

String htmlEscape(const String& in) {
  String out;
  out.reserve(in.length() + 8);
  for (size_t i = 0; i < in.length(); ++i) {
    const char c = in.charAt(i);
    if (c == '&') out += F("&amp;");
    else if (c == '<') out += F("&lt;");
    else if (c == '>') out += F("&gt;");
    else if (c == '"') out += F("&quot;");
    else out += c;
  }
  return out;
}

String ssidOptionsHtml() {
  if (g_scanOptionsHtml.length() > 0) {
    return g_scanOptionsHtml;
  }
  return F("<option value=\"\">(scan in progress)</option>");
}

void refreshScanResults() {
  const int count = WiFi.scanNetworks();
  String opts;
  if (count <= 0) {
    opts = F("<option value=\"\">(no networks found)</option>");
  } else {
    for (int i = 0; i < count; ++i) {
      const String ssid = WiFi.SSID(i);
      if (ssid.length() == 0) continue;
      opts += F("<option value=\"");
      opts += htmlEscape(ssid);
      opts += F("\">");
      opts += htmlEscape(ssid);
      opts += F(" (");
      opts += String(WiFi.RSSI(i));
      opts += F(" dBm");
      if (WiFi.encryptionType(i) != ENC_TYPE_NONE) opts += F(", locked");
      opts += F(")</option>");
    }
  }
  g_scanOptionsHtml = opts;
  g_lastScanMs = millis();
}

String urlDecode(const String& s) {
  String out;
  out.reserve(s.length());
  for (size_t i = 0; i < s.length(); ++i) {
    char c = s.charAt(i);
    if (c == '+') {
      out += ' ';
      continue;
    }
    if (c == '%' && i + 2 < s.length()) {
      const char a = s.charAt(i + 1);
      const char b = s.charAt(i + 2);
      const auto hex = [](char h) -> int {
        if (h >= '0' && h <= '9') return h - '0';
        if (h >= 'A' && h <= 'F') return h - 'A' + 10;
        if (h >= 'a' && h <= 'f') return h - 'a' + 10;
        return -1;
      };
      const int hi = hex(a);
      const int lo = hex(b);
      if (hi >= 0 && lo >= 0) {
        out += (char)((hi << 4) | lo);
        i += 2;
        continue;
      }
    }
    out += c;
  }
  return out;
}

bool bodyField(const String& body, const char* key, String& out) {
  const String needle = String(key) + '=';
  int start = body.indexOf(needle);
  if (start < 0) return false;
  start += needle.length();
  int end = body.indexOf('&', start);
  if (end < 0) end = body.length();
  out = urlDecode(body.substring(start, end));
  return true;
}

void sendPortalPage(const String& note = "") {
  String serial;
  if (!nvs::getSerial(serial) || serial.length() == 0) {
    serial = F("Lynx");
  }
  String deviceId;
  String apiBase;
  String token;
  nvs::getDeviceId(deviceId);
  nvs::getApiBase(apiBase);
  nvs::getDeviceToken(token);

  String html;
  html.reserve(3800);
  html += F("<!doctype html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>");
  html += F("<title>Lynx Wi-Fi Setup</title><style>body{font-family:system-ui;margin:1rem;background:#0f1512;color:#e8efe8}main{max-width:620px;margin:0 auto}label{display:block;margin:.8rem 0 .25rem}input,select,button{width:100%;padding:.7rem;border-radius:8px;border:1px solid #3a4a40;background:#162019;color:#e8efe8}button{margin-top:1rem;background:#77e1a8;color:#03110a;font-weight:700;border:none}small,code{color:#b8c8bc}.note{padding:.6rem .8rem;border:1px dashed #3a4a40;border-radius:8px;margin:.7rem 0}</style></head><body><main>");
  html += F("<h1>Lynx Wi-Fi setup</h1><p>Connect this device to your home Wi-Fi.</p>");
  if (note.length() > 0) {
    html += F("<p class='note'>");
    html += htmlEscape(note);
    html += F("</p>");
  }
  html += F("<form method='POST' action='/'><label for='wifi_ssid'>Wi-Fi network</label>");
  html += F("<select id='wifi_ssid' name='wifi_ssid' required><option value=''>Select network…</option>");
  html += ssidOptionsHtml();
  html += F("</select><label for='wifi_password'>Wi-Fi password</label><input id='wifi_password' name='wifi_password' type='password' autocomplete='current-password'/>");
  html += F("<button type='submit'>Save & restart</button></form>");
  html += F("<p class='note'><strong>No manual device ID/token entry required.</strong><br/>");
  html += F("device_id: <code>");
  html += htmlEscape(deviceId);
  html += F("</code><br/>api_base: <code>");
  html += htmlEscape(apiBase);
  html += F("</code><br/>token: <code>");
  html += (token.length() > 0 ? F("present") : F("missing"));
  html += F("</code></p></main></body></html>");
  g_server.send(200, F("text/html; charset=utf-8"), html);
}

bool applyProvisioning(const String& ssid, const String& pass, const String& deviceIdMaybe,
                       const String& tokenMaybe, const String& apiBaseMaybe, String& error) {
  if (ssid.length() == 0) {
    error = F("wifi_ssid is required");
    return false;
  }

  String deviceId = deviceIdMaybe;
  if (deviceId.length() == 0) nvs::getDeviceId(deviceId);
  String token = tokenMaybe;
  if (token.length() == 0) nvs::getDeviceToken(token);
  if (deviceId.length() == 0 || token.length() == 0) {
    error = F("device_id/device_token missing; claim or issue token first");
    return false;
  }

  nvs::setWifi(ssid, pass);
  nvs::setDeviceId(deviceId);
  nvs::setDeviceToken(token);
  if (apiBaseMaybe.length() > 0) {
    nvs::setApiBase(apiBaseMaybe);
  }
  nvs::setOwnerBound(true);
  return true;
}

void handleProvisionPost() {
  String ssid;
  String pass;
  String deviceId;
  String token;
  String apiBase;

  const String contentType = g_server.header(F("Content-Type"));
  if (contentType.indexOf(F("application/json")) >= 0) {
    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, g_server.arg("plain"));
    if (err) {
      g_server.send(400, F("application/json"),
                    F("{\"ok\":false,\"error\":\"bad_json\"}"));
      return;
    }
    ssid = doc["wifi_ssid"] | "";
    pass = doc["wifi_password"] | "";
    deviceId = doc["device_id"] | "";
    token = doc["device_token"] | "";
    apiBase = doc["api_base"] | "";
  } else {
    // Handles application/x-www-form-urlencoded from Safari top-level form fallback.
    const String body = g_server.arg("plain");
    bodyField(body, "wifi_ssid", ssid);
    bodyField(body, "wifi_password", pass);
    bodyField(body, "device_id", deviceId);
    bodyField(body, "device_token", token);
    bodyField(body, "api_base", apiBase);
    if (ssid.length() == 0) ssid = g_server.arg("wifi_ssid");
    if (pass.length() == 0) pass = g_server.arg("wifi_password");
    if (deviceId.length() == 0) deviceId = g_server.arg("device_id");
    if (token.length() == 0) token = g_server.arg("device_token");
    if (apiBase.length() == 0) apiBase = g_server.arg("api_base");
  }

  String error;
  if (!applyProvisioning(ssid, pass, deviceId, token, apiBase, error)) {
    if (contentType.indexOf(F("application/json")) >= 0) {
      g_server.send(409, F("application/json"),
                    String(F("{\"ok\":false,\"error\":\"")) + error + F("\"}"));
    } else {
      sendPortalPage(error);
    }
    return;
  }

  Serial.printf("[wifi] provisioned ssid=%s\n", ssid.c_str());
  if (contentType.indexOf(F("application/json")) >= 0) {
    g_server.send(200, F("application/json"), F("{\"ok\":true,\"restarting\":true}"));
  } else {
    g_server.send(200, F("text/html; charset=utf-8"),
                  F("<html><body><h2>Saved. Restarting…</h2></body></html>"));
  }
  delay(250);
  ESP.restart();
}

void startSoftApPortal() {
  if (g_softApActive) return;

  String serial;
  if (!nvs::getSerial(serial) || serial.length() == 0) {
    String deviceId;
    if (nvs::getDeviceId(deviceId) && deviceId.length() >= 4) {
      serial = deviceId.substring(deviceId.length() - 4);
    } else {
      serial = F("setup");
    }
  }
  const String ssid = softApSsid(serial);

  WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);
  delay(50);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  WiFi.softAP(ssid.c_str());
  g_dns.start(53, "*", IPAddress(192, 168, 4, 1));

  g_server.on("/", HTTP_GET, []() { sendPortalPage(); });
  g_server.on("/", HTTP_POST, handleProvisionPost);
  g_server.on("/generate_204", HTTP_ANY, []() { sendPortalPage(); });
  g_server.on("/hotspot-detect.html", HTTP_ANY, []() { sendPortalPage(); });
  g_server.on("/fwlink", HTTP_ANY, []() { sendPortalPage(); });
  g_server.onNotFound([]() { sendPortalPage(); });
  g_server.begin();
  refreshScanResults();
  g_softApActive = true;
  Serial.printf("[wifi] SoftAP portal started ssid=%s ip=%s\n", ssid.c_str(),
                WiFi.softAPIP().toString().c_str());
}

void stopSoftApPortal() {
  if (!g_softApActive) return;
  g_server.stop();
  g_dns.stop();
  WiFi.softAPdisconnect(true);
  g_softApActive = false;
  Serial.println(F("[wifi] SoftAP portal stopped"));
}

void handleResetButton() {
  const bool pressed = digitalRead(LYNX_FLASH_BUTTON_PIN) == LOW;
  const uint32_t now = millis();
  if (!pressed) {
    g_flashPressedAtMs = 0;
    g_resetTriggered = false;
    return;
  }
  if (g_flashPressedAtMs == 0) {
    g_flashPressedAtMs = now;
    return;
  }
  if (g_resetTriggered) return;
  if (now - g_flashPressedAtMs >= LYNX_WIFI_RESET_HOLD_MS) {
    g_resetTriggered = true;
    Serial.println(F("[wifi] FLASH held >=4s — clearing Wi‑Fi settings"));
    nvs::clearWifi();
    signalResetAndRestart();
  }
}

}  // namespace

bool begin() {
  pinMode(LYNX_FLASH_BUTTON_PIN, INPUT_PULLUP);
  pinMode(LYNX_STATUS_LED_PIN, OUTPUT);
  setStatusLed(false);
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
    startSoftApPortal();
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
    stopSoftApPortal();
    return true;
  }

  Serial.println(F("[wifi] connect timeout / failed — continuing offline"));
  startSoftApPortal();
  return false;
}

bool isConnected() {
  return WiFi.status() == WL_CONNECTED;
}

void loop() {
  handleResetButton();
  if (isConnected()) {
    stopSoftApPortal();
    return;
  }
  if (!g_softApActive) {
    startSoftApPortal();
  }
  g_dns.processNextRequest();
  g_server.handleClient();
  if (millis() - g_lastScanMs >= kScanRefreshMs) {
    refreshScanResults();
  }
}

String softApSsid(const String& serialOrShortId) {
  String suffix = serialOrShortId;
  if (suffix.length() > 4) {
    suffix = suffix.substring(suffix.length() - 4);
  }
  return String(F("Lynx-")) + suffix;
}

bool inSoftApMode() {
  return g_softApActive;
}

}  // namespace wifi
}  // namespace lynx
