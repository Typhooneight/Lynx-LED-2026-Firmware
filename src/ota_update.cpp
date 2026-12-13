#include "ota_update.h"

#include <ArduinoJson.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266WiFi.h>
#include <Updater.h>
#include <WiFiClientSecure.h>
#include <bearssl/bearssl_hash.h>

#include "config.h"
#include "wifi_manager.h"

namespace lynx {
namespace ota {
namespace {

constexpr uint16_t kTlsRxBuf = 4096;
constexpr uint16_t kTlsTxBuf = 512;
constexpr uint32_t kHttpTimeoutMs = 60000;
constexpr size_t kStreamChunk = 512;
constexpr size_t kSha256HexLen = 64;
constexpr size_t kSha256BinLen = 32;

WiFiClientSecure g_otaTls;

void resetTls() {
  g_otaTls.stop();
  g_otaTls.setBufferSizes(kTlsRxBuf, kTlsTxBuf);
  // Same v1 policy as Ace Host client: Let’s Encrypt without full trust store.
  g_otaTls.setInsecure();
}

bool looksLikeManifestUrl(const String& url) {
  const int q = url.indexOf('?');
  String path = q >= 0 ? url.substring(0, q) : url;
  path.toLowerCase();
  return path.endsWith(F("manifest.json"));
}

bool parseSha256Hex(const String& hexIn, uint8_t out[kSha256BinLen]) {
  String hex = hexIn;
  hex.trim();
  hex.toLowerCase();
  if (hex.startsWith(F("0x"))) {
    hex.remove(0, 2);
  }
  if (hex.length() != kSha256HexLen) {
    return false;
  }
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9') {
      return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
      return 10 + (c - 'a');
    }
    return -1;
  };
  for (size_t i = 0; i < kSha256BinLen; ++i) {
    const int hi = nibble(hex.charAt((int)(i * 2)));
    const int lo = nibble(hex.charAt((int)(i * 2 + 1)));
    if (hi < 0 || lo < 0) {
      return false;
    }
    out[i] = (uint8_t)((hi << 4) | lo);
  }
  return true;
}

String sha256ToHex(const uint8_t digest[kSha256BinLen]) {
  static const char* kHex = "0123456789abcdef";
  String out;
  out.reserve(kSha256HexLen);
  for (size_t i = 0; i < kSha256BinLen; ++i) {
    out += kHex[(digest[i] >> 4) & 0x0f];
    out += kHex[digest[i] & 0x0f];
  }
  return out;
}

bool fetchHttpsBody(const String& url, String& bodyOut, int& httpCode) {
  bodyOut = "";
  httpCode = 0;
  resetTls();

  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);
  // GitHub Releases CDN + latest/download hops — follow across hosts.
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  http.setRedirectLimit(8);

  if (!http.begin(g_otaTls, url)) {
    Serial.printf("[ota] begin failed url=%s\n", url.c_str());
    return false;
  }
  http.addHeader(F("User-Agent"), F("Lynx-LED-2026-Firmware"));
  http.addHeader(F("Accept"), F("*/*"));
  http.addHeader(F("Connection"), F("close"));

  httpCode = http.GET();
  if (httpCode != 200) {
    Serial.printf("[ota] GET %s → %d\n", url.c_str(), httpCode);
    http.end();
    g_otaTls.stop();
    return false;
  }
  bodyOut = http.getString();
  http.end();
  g_otaTls.stop();
  return true;
}

bool fetchManifest(const String& manifestUrl, String& version, String& binUrl, String& sha256,
                   String& minHw) {
  String body;
  int code = 0;
  Serial.printf("[ota] fetching manifest %s\n", manifestUrl.c_str());
  if (!fetchHttpsBody(manifestUrl, body, code)) {
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    Serial.println(F("[ota] manifest JSON parse error"));
    return false;
  }

  if (!doc["version"].isNull()) {
    version = doc["version"].as<String>();
  }
  if (!doc["url"].isNull()) {
    binUrl = doc["url"].as<String>();
  }
  if (!doc["sha256"].isNull()) {
    sha256 = doc["sha256"].as<String>();
  }
  if (!doc["min_hw"].isNull()) {
    minHw = doc["min_hw"].as<String>();
  }
  return binUrl.length() > 0 && sha256.length() > 0 && version.length() > 0;
}

/**
 * Stream HTTPS .bin into the inactive OTA slot while hashing.
 * Only commits (Update.end(true)) when sha256 matches.
 *
 * GitHub Releases return 302 → release-assets.githubusercontent.com. After that
 * hop, ESP8266HTTPClient often reports !connected() before the body is readable;
 * the old `while (connected || available)` loop exited immediately → empty_image.
 * Read until Content-Length (or timeout), not until connected() goes false.
 */
const char* downloadVerifyFlash(const String& binUrl, const uint8_t expected[kSha256BinLen]) {
  resetTls();

  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);
  // FORCE: GitHub CDN redirect must be followed even across hosts.
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  http.setRedirectLimit(8);

  if (!http.begin(g_otaTls, binUrl)) {
    return "begin_failed";
  }
  http.addHeader(F("User-Agent"), F("Lynx-LED-2026-Firmware"));
  http.addHeader(F("Accept"), F("application/octet-stream"));
  http.addHeader(F("Connection"), F("close"));

  const int code = http.GET();
  if (code != 200) {
    Serial.printf("[ota] bin GET → %d\n", code);
    http.end();
    g_otaTls.stop();
    return "http_error";
  }

  const int contentLength = http.getSize();
  WiFiClient& stream = http.getStream();

  // ESP8266 Updater requires a max size up front (no UPDATE_SIZE_UNKNOWN).
  // Prefer Content-Length; otherwise reserve free OTA slot and end(evenIfRemaining).
  const size_t freeSpace = ESP.getFreeSketchSpace();
  size_t updateSize = freeSpace;
  bool knownLength = false;
  if (contentLength > 0) {
    if ((size_t)contentLength > freeSpace) {
      Serial.printf("[ota] image %d > free %u\n", contentLength, (unsigned)freeSpace);
      http.end();
      g_otaTls.stop();
      return "too_large";
    }
    updateSize = (size_t)contentLength;
    knownLength = true;
  }

  Serial.printf("[ota] downloading len=%d free=%u connected=%d avail=%d\n", contentLength,
                (unsigned)freeSpace, http.connected() ? 1 : 0, stream.available());

  if (!Update.begin(updateSize)) {
    Serial.printf("[ota] Update.begin failed err=%u\n", (unsigned)Update.getError());
    http.end();
    g_otaTls.stop();
    return "flash_begin";
  }

  br_sha256_context shaCtx;
  br_sha256_init(&shaCtx);

  uint8_t buf[kStreamChunk];
  size_t written = 0;
  const uint32_t started = millis();
  uint32_t lastProgressMs = started;

  while (true) {
    if (knownLength && written >= updateSize) {
      break;
    }

    size_t avail = stream.available();
    if (avail == 0) {
      // Wait for first/next bytes — do not treat !connected as EOF when length known
      // and we still need data (common after GitHub CDN redirect).
      if (millis() - started > kHttpTimeoutMs) {
        Serial.printf("[ota] stream timeout written=%u\n", (unsigned)written);
        Update.end(false);
        http.end();
        g_otaTls.stop();
        return written == 0 ? "timeout" : "timeout_partial";
      }
      if (!knownLength && !http.connected() && !stream.available()) {
        break;
      }
      delay(1);
      yield();
      continue;
    }

    const size_t need =
        knownLength ? (updateSize - written) : kStreamChunk;
    const size_t toRead = avail > kStreamChunk ? kStreamChunk : avail;
    const size_t nWant = toRead > need ? need : toRead;
    const int n = stream.readBytes(buf, nWant);
    if (n <= 0) {
      delay(1);
      yield();
      continue;
    }

    br_sha256_update(&shaCtx, buf, (size_t)n);
    const size_t w = Update.write(buf, (size_t)n);
    if (w != (size_t)n) {
      Serial.println(F("[ota] Update.write short"));
      Update.end(false);
      http.end();
      g_otaTls.stop();
      return "flash_write";
    }
    written += (size_t)n;

    if (millis() - lastProgressMs >= 2000) {
      lastProgressMs = millis();
      Serial.printf("[ota] progress %u/%u\n", (unsigned)written,
                    knownLength ? (unsigned)updateSize : 0);
    }
    yield();
  }

  http.end();
  g_otaTls.stop();

  if (written == 0) {
    Serial.println(F("[ota] empty_image (no bytes after GET 200)"));
    Update.end(false);
    return "empty_image";
  }
  if (knownLength && written != updateSize) {
    Serial.printf("[ota] size mismatch got=%u expect=%u\n", (unsigned)written,
                  (unsigned)updateSize);
    Update.end(false);
    return "size_mismatch";
  }

  uint8_t digest[kSha256BinLen];
  br_sha256_out(&shaCtx, digest);

  if (memcmp(digest, expected, kSha256BinLen) != 0) {
    Serial.printf("[ota] sha256 mismatch got=%s\n", sha256ToHex(digest).c_str());
    Update.end(false);  // discard staged image — do not flash
    return "sha256_mismatch";
  }

  // evenIfRemaining=true when Content-Length was absent (sized to freeSpace).
  if (!Update.end(!knownLength)) {
    Serial.printf("[ota] Update.end failed err=%u\n", (unsigned)Update.getError());
    return "flash_end";
  }

  Serial.printf("[ota] verified sha256 ok, wrote %u bytes\n", (unsigned)written);
  return nullptr;
}

}  // namespace

bool isNewerVersion(const String& remote, const String& local) {
  auto nextPart = [](const String& s, int& idx) -> long {
    while (idx < (int)s.length() && (s.charAt(idx) == 'v' || s.charAt(idx) == 'V' ||
                                     s.charAt(idx) == ' ' || s.charAt(idx) == '.')) {
      ++idx;
    }
    if (idx >= (int)s.length()) {
      return 0;
    }
    long n = 0;
    bool any = false;
    while (idx < (int)s.length()) {
      const char c = s.charAt(idx);
      if (c < '0' || c > '9') {
        break;
      }
      any = true;
      n = n * 10 + (c - '0');
      ++idx;
    }
    (void)any;
    return n;
  };

  int ri = 0;
  int li = 0;
  for (int part = 0; part < 4; ++part) {
    const long rv = nextPart(remote, ri);
    const long lv = nextPart(local, li);
    if (rv > lv) {
      return true;
    }
    if (rv < lv) {
      return false;
    }
  }
  return false;
}

Outcome handleNudge(const String& payloadJson) {
  Outcome out{Result::Error, "bad_payload"};

  if (!wifi::isConnected()) {
    out.error = "wifi_down";
    return out;
  }

  JsonDocument doc;
  if (payloadJson.length() == 0 || deserializeJson(doc, payloadJson)) {
    return out;
  }

  String version = doc["version"].isNull() ? "" : doc["version"].as<String>();
  String url = doc["url"].isNull() ? "" : doc["url"].as<String>();
  String sha256 = doc["sha256"].isNull() ? "" : doc["sha256"].as<String>();
  String minHw = doc["min_hw"].isNull() ? "" : doc["min_hw"].as<String>();

  // Ace Host usually inlines manifest fields. If `url` is a manifest, resolve it.
  if (url.length() > 0 && looksLikeManifestUrl(url)) {
    String mVersion, mUrl, mSha, mHw;
    if (!fetchManifest(url, mVersion, mUrl, mSha, mHw)) {
      out.error = "manifest_fetch";
      return out;
    }
    if (version.length() == 0) {
      version = mVersion;
    }
    if (sha256.length() == 0) {
      sha256 = mSha;
    }
    if (minHw.length() == 0) {
      minHw = mHw;
    }
    url = mUrl;
  }

  if (version.length() == 0 || url.length() == 0 || sha256.length() == 0) {
    out.error = "missing_fields";
    return out;
  }

  if (version == LYNX_FIRMWARE_VERSION) {
    Serial.printf("[ota] already on %s — ignored\n", LYNX_FIRMWARE_VERSION);
    out.result = Result::Ignored;
    out.error = "already_current";
    return out;
  }

  if (minHw.length() > 0 && minHw != LYNX_HW_REVISION) {
    Serial.printf("[ota] min_hw=%s local=%s — ignored\n", minHw.c_str(), LYNX_HW_REVISION);
    out.result = Result::Ignored;
    out.error = "hw_mismatch";
    return out;
  }

  uint8_t expected[kSha256BinLen];
  if (!parseSha256Hex(sha256, expected)) {
    out.error = "bad_sha256";
    return out;
  }

  Serial.printf("[ota] nudge → version=%s url=%s\n", version.c_str(), url.c_str());
  const char* err = downloadVerifyFlash(url, expected);
  if (err) {
    Serial.printf("[ota] failed error=%s\n", err);
    out.result = Result::Error;
    out.error = err;
    return out;
  }

  out.result = Result::OkReboot;
  out.error = nullptr;
  return out;
}

}  // namespace ota
}  // namespace lynx
