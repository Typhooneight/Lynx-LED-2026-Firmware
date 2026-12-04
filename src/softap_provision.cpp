#include "softap_provision.h"

#include <ArduinoJson.h>
#include <DNSServer.h>
#include <ESP8266WebServer.h>
#include <ESP8266WiFi.h>

#include "config.h"
#include "nvs_store.h"
#include "wifi_manager.h"

namespace lynx {
namespace softap {
namespace {

constexpr uint16_t kHttpPort = 80;
constexpr uint16_t kDnsPort = 53;
const IPAddress kApIp(192, 168, 4, 1);
const IPAddress kApGw(192, 168, 4, 1);
const IPAddress kApMask(255, 255, 255, 0);

Mode g_mode = Mode::Idle;
ESP8266WebServer* g_http = nullptr;
DNSServer* g_dns = nullptr;
String g_apSsid;
bool g_started = false;

String lowerCopy(String s) {
  s.toLowerCase();
  return s;
}

bool idsEqual(const String& a, const String& b) {
  return lowerCopy(a) == lowerCopy(b);
}

String chipSuffix() {
  // Last 4 hex of chip id — stable when serial/device_id not burned yet.
  char buf[9];
  snprintf(buf, sizeof(buf), "%04X", (unsigned)(ESP.getChipId() & 0xFFFF));
  return String(buf);
}

void sendCors() {
  if (!g_http) {
    return;
  }
  g_http->sendHeader(F("Access-Control-Allow-Origin"), F("*"));
  g_http->sendHeader(F("Access-Control-Allow-Methods"), F("GET, POST, OPTIONS"));
  g_http->sendHeader(F("Access-Control-Allow-Headers"),
                     F("Content-Type, Authorization, X-Requested-With"));
  g_http->sendHeader(F("Access-Control-Max-Age"), F("600"));
}

void sendJson(int code, const String& body) {
  sendCors();
  g_http->send(code, F("application/json"), body);
}

void sendJsonOk(const char* message) {
  JsonDocument doc;
  doc["ok"] = true;
  doc["message"] = message;
  doc["joining_sta"] = true;
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

void sendJsonErr(int code, const char* error) {
  JsonDocument doc;
  doc["ok"] = false;
  doc["error"] = error;
  String out;
  serializeJson(doc, out);
  sendJson(code, out);
}

void handleOptions() {
  sendCors();
  g_http->send(204);
}

void handleStatus() {
  String serial;
  String deviceId;
  nvs::getSerial(serial);
  nvs::getDeviceId(deviceId);
  String wifiSsid;
  const bool hasWifi = nvs::getWifiSsid(wifiSsid) && wifiSsid.length() > 0;
  String token;
  const bool hasToken = nvs::getDeviceToken(token) && token.length() > 0;

  JsonDocument doc;
  doc["ok"] = true;
  doc["v"] = LYNX_API_PAYLOAD_V;
  doc["ap_ssid"] = g_apSsid;
  doc["ap_ip"] = F("192.168.4.1");
  doc["serial"] = serial;
  doc["device_id"] = deviceId;
  doc["has_wifi"] = hasWifi;
  doc["has_device_token"] = hasToken;
  doc["owner_bound"] = nvs::getOwnerBound();
  doc["firmware_version"] = LYNX_FIRMWARE_VERSION;
  doc["hw_revision"] = LYNX_HW_REVISION;
  doc["listening"] = (g_mode == Mode::Listening);
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

String htmlEscape(const String& in) {
  String out;
  out.reserve(in.length() + 8);
  for (size_t i = 0; i < in.length(); ++i) {
    const char c = in[i];
    switch (c) {
      case '&':
        out += F("&amp;");
        break;
      case '<':
        out += F("&lt;");
        break;
      case '>':
        out += F("&gt;");
        break;
      case '"':
        out += F("&quot;");
        break;
      default:
        out += c;
        break;
    }
  }
  return out;
}

void handleRootGet() {
  String serial;
  String deviceId;
  nvs::getSerial(serial);
  nvs::getDeviceId(deviceId);

  String page;
  page.reserve(2800);
  page += F("<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
            "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
            "<title>Lynx LED setup</title>"
            "<style>"
            "body{font-family:system-ui,sans-serif;max-width:28rem;margin:1.5rem auto;padding:0 1rem;"
            "background:#0f1419;color:#e8eef4}"
            "h1{font-size:1.35rem;margin:0 0 .35rem}"
            "p{color:#9aa8b5;font-size:.95rem;line-height:1.4}"
            "label{display:block;margin:.85rem 0 .3rem;font-size:.85rem;color:#c5d0da}"
            "input{width:100%;box-sizing:border-box;padding:.55rem .65rem;border-radius:6px;"
            "border:1px solid #3a4652;background:#1a222b;color:#e8eef4}"
            "button{margin-top:1.1rem;width:100%;padding:.7rem;border:0;border-radius:6px;"
            "background:#2f9e6b;color:#fff;font-weight:600;font-size:1rem}"
            "code{background:#1a222b;padding:.1rem .3rem;border-radius:4px}"
            "#msg{margin-top:1rem;min-height:1.4rem}"
            ".err{color:#f07178}.ok{color:#7fd99a}"
            "</style></head><body>");
  page += F("<h1>Lynx LED setup</h1>");
  page += F("<p>Connect this device to your home Wi‑Fi. Primary path is the Lynx PWA "
            "JSON POST; this page is a manual fallback.</p>");
  page += F("<p>AP <code>");
  page += htmlEscape(g_apSsid);
  page += F("</code> · ");
  if (serial.length()) {
    page += F("serial <code>");
    page += htmlEscape(serial);
    page += F("</code>");
  } else if (deviceId.length()) {
    page += F("device <code>");
    page += htmlEscape(deviceId.substring(0, 8));
    page += F("…</code>");
  } else {
    page += F("identity not burned yet — will store <code>device_id</code> from the form");
  }
  page += F("</p><form id=\"f\">");
  page += F("<label>Wi‑Fi SSID</label><input name=\"wifi_ssid\" required autocomplete=\"off\">");
  page += F("<label>Wi‑Fi password</label>"
            "<input name=\"wifi_password\" type=\"password\" autocomplete=\"off\">");
  page += F("<label>device_id (UUID)</label><input name=\"device_id\" required value=\"");
  page += htmlEscape(deviceId);
  page += F("\">");
  page += F("<label>device_token</label>"
            "<input name=\"device_token\" required autocomplete=\"off\">");
  page += F("<label>api_base</label><input name=\"api_base\" value=\"");
  String apiBase;
  nvs::getApiBase(apiBase);
  page += htmlEscape(apiBase);
  page += F("\">");
  page += F("<button type=\"submit\">Save &amp; join Wi‑Fi</button></form>"
            "<p id=\"msg\"></p>");
  page += F("<script>"
            "const f=document.getElementById('f'),m=document.getElementById('msg');"
            "f.addEventListener('submit',async e=>{"
            "e.preventDefault();m.className='';m.textContent='Sending…';"
            "const fd=new FormData(f);const body={};"
            "for(const[k,v]of fd.entries())body[k]=String(v);"
            "try{"
            "const r=await fetch('/',{method:'POST',"
            "headers:{'Content-Type':'application/json'},"
            "body:JSON.stringify(body)});"
            "const j=await r.json().catch(()=>({}));"
            "if(!r.ok||!j.ok){m.className='err';m.textContent=j.error||('HTTP '+r.status);return;}"
            "m.className='ok';m.textContent='Saved — joining home Wi‑Fi. You can leave this AP.';"
            "}catch(err){m.className='err';m.textContent=String(err);}"
            "});"
            "</script></body></html>");

  sendCors();
  g_http->send(200, F("text/html; charset=utf-8"), page);
}

bool applyProvisionJson(JsonObjectConst obj, const char*& errOut) {
  const char* wifiSsid = obj["wifi_ssid"] | "";
  const char* wifiPassword = obj["wifi_password"] | "";
  const char* deviceIdIn = obj["device_id"] | "";
  const char* deviceToken = obj["device_token"] | "";
  const char* apiBase = obj["api_base"] | "";

  if (wifiSsid[0] == '\0') {
    errOut = "wifi_ssid_required";
    return false;
  }
  if (deviceIdIn[0] == '\0') {
    errOut = "device_id_required";
    return false;
  }
  if (deviceToken[0] == '\0') {
    errOut = "device_token_required";
    return false;
  }

  String burnedId;
  if (nvs::getDeviceId(burnedId) && burnedId.length() > 0) {
    if (!idsEqual(burnedId, String(deviceIdIn))) {
      errOut = "device_id_mismatch";
      return false;
    }
  } else {
    nvs::setDeviceId(String(deviceIdIn));
  }

  String base = apiBase[0] ? String(apiBase) : String(LYNX_DEFAULT_API_BASE);
  while (base.endsWith("/")) {
    base.remove(base.length() - 1);
  }
  if (base.endsWith("/api")) {
    base.remove(base.length() - 4);
  }

  nvs::setWifi(String(wifiSsid), String(wifiPassword));
  nvs::setDeviceToken(String(deviceToken));  // also erases claim_secret
  nvs::clearClaimSecret();
  nvs::setApiBase(base);
  nvs::setOwnerBound(true);

  errOut = nullptr;
  return true;
}

void handleProvisionPost() {
  if (g_mode != Mode::Listening) {
    sendJsonErr(409, "not_listening");
    return;
  }

  // Raw JSON body lands in arg("plain"); form fields are named args.
  String body = g_http->arg(F("plain"));
  if (body.length() == 0 && g_http->hasArg(F("wifi_ssid"))) {
    JsonDocument formDoc;
    formDoc["wifi_ssid"] = g_http->arg(F("wifi_ssid"));
    formDoc["wifi_password"] = g_http->arg(F("wifi_password"));
    formDoc["device_id"] = g_http->arg(F("device_id"));
    formDoc["device_token"] = g_http->arg(F("device_token"));
    formDoc["api_base"] = g_http->arg(F("api_base"));
    serializeJson(formDoc, body);
  }
  if (body.length() == 0) {
    sendJsonErr(400, "empty_body");
    return;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, body);
  if (err) {
    sendJsonErr(400, "invalid_json");
    return;
  }

  const char* applyErr = nullptr;
  if (!applyProvisionJson(doc.as<JsonObjectConst>(), applyErr)) {
    const int code = (applyErr && strcmp(applyErr, "device_id_mismatch") == 0) ? 403 : 400;
    sendJsonErr(code, applyErr ? applyErr : "bad_request");
    return;
  }

  Serial.println(F("[softap] provision accepted — will leave SoftAP and join STA"));
  g_mode = Mode::ProvisionAccepted;
  sendJsonOk("provisioned");
}

void handleCaptiveRedirect() {
  sendCors();
  g_http->sendHeader(F("Location"), F("http://192.168.4.1/"), true);
  g_http->send(302, F("text/plain"), F("Redirecting to Lynx setup"));
}

void handleNotFound() {
  // Captive portals probe many paths; steer them to the setup page.
  const String uri = g_http->uri();
  if (uri.endsWith(F(".json")) || uri.indexOf(F("/status")) >= 0) {
    handleStatus();
    return;
  }
  if (g_http->method() == HTTP_OPTIONS) {
    handleOptions();
    return;
  }
  if (g_http->method() == HTTP_POST) {
    handleProvisionPost();
    return;
  }
  handleCaptiveRedirect();
}

void registerRoutes() {
  g_http->on(F("/"), HTTP_OPTIONS, handleOptions);
  g_http->on(F("/"), HTTP_GET, handleRootGet);
  g_http->on(F("/"), HTTP_POST, handleProvisionPost);
  g_http->on(F("/provision"), HTTP_OPTIONS, handleOptions);
  g_http->on(F("/provision"), HTTP_POST, handleProvisionPost);
  g_http->on(F("/status"), HTTP_OPTIONS, handleOptions);
  g_http->on(F("/status"), HTTP_GET, handleStatus);
  g_http->on(F("/generate_204"), HTTP_GET, handleCaptiveRedirect);
  g_http->on(F("/gen_204"), HTTP_GET, handleCaptiveRedirect);
  g_http->on(F("/hotspot-detect.html"), HTTP_GET, handleRootGet);
  g_http->on(F("/ncsi.txt"), HTTP_GET, handleCaptiveRedirect);
  g_http->on(F("/connecttest.txt"), HTTP_GET, handleCaptiveRedirect);
  g_http->on(F("/fwlink/"), HTTP_GET, handleCaptiveRedirect);
  g_http->on(F("/canonical.html"), HTTP_GET, handleRootGet);
  g_http->onNotFound(handleNotFound);
}

}  // namespace

bool begin() {
  g_mode = Mode::Idle;
  g_started = true;
  return true;
}

String apSsid() {
  String serial;
  if (nvs::getSerial(serial) && serial.length() > 0) {
    return wifi::softApSsid(serial);
  }
  String deviceId;
  if (nvs::getDeviceId(deviceId) && deviceId.length() >= 4) {
    // Prefer first hex group without hyphens for a short stable suffix.
    String compact = deviceId;
    compact.replace("-", "");
    if (compact.length() >= 4) {
      return wifi::softApSsid(compact.substring(0, 4));
    }
    return wifi::softApSsid(deviceId);
  }
  return wifi::softApSsid(chipSuffix());
}

bool startListening() {
  if (!g_started) {
    begin();
  }
  if (g_mode == Mode::Listening) {
    return true;
  }

  g_apSsid = apSsid();
  Serial.printf("[softap] starting AP ssid=%s ip=192.168.4.1\n", g_apSsid.c_str());

  // SoftAP (+ STA attempt later). Keep AP until provisioned.
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(kApIp, kApGw, kApMask);
  const bool ok = WiFi.softAP(g_apSsid.c_str(), nullptr, 1, false, 4);
  if (!ok) {
    Serial.println(F("[softap] softAP failed"));
    g_mode = Mode::Idle;
    return false;
  }

  if (!g_dns) {
    g_dns = new DNSServer();
  }
  g_dns->setErrorReplyCode(DNSReplyCode::NoError);
  g_dns->start(kDnsPort, "*", kApIp);

  if (!g_http) {
    g_http = new ESP8266WebServer(kHttpPort);
  }
  registerRoutes();
  g_http->begin();

  g_mode = Mode::Listening;
  Serial.println(F("[softap] listening on http://192.168.4.1/ (POST JSON or form)"));
  return true;
}

void loop() {
  if (g_mode != Mode::Listening && g_mode != Mode::ProvisionAccepted) {
    return;
  }
  if (g_dns) {
    g_dns->processNextRequest();
  }
  if (g_http) {
    g_http->handleClient();
  }
}

Mode mode() {
  return g_mode;
}

bool isListening() {
  return g_mode == Mode::Listening;
}

void stop() {
  if (g_http) {
    g_http->stop();
    delete g_http;
    g_http = nullptr;
  }
  if (g_dns) {
    g_dns->stop();
    delete g_dns;
    g_dns = nullptr;
  }
  WiFi.softAPdisconnect(true);
  if (g_mode == Mode::Listening || g_mode == Mode::ProvisionAccepted) {
    g_mode = Mode::Idle;
  }
  Serial.println(F("[softap] stopped"));
}

bool leaveSoftApAndJoinSta(uint32_t timeoutMs) {
  stop();
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  const bool online = wifi::connectFromNvs(timeoutMs);
  g_mode = Mode::JoinedSta;
  return online;
}

}  // namespace softap
}  // namespace lynx
