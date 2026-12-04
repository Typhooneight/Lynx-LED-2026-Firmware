#pragma once
/**
 * HTTPS OTA pull for Ace Host `ota_nudge` cmds.
 *
 * Payload (mqtt-style-http-api.md):
 *   { "version", "url", "sha256", "min_hw"? }
 *
 * `url` may be the firmware .bin (Ace Host path) or a release `manifest.json`
 * (device then GETs the manifest and pulls its `url`).
 *
 * Trust (v1): HTTPS + sha256 of image bytes. No GitHub token on device.
 * Flash: ESP8266 Updater (OTA slot); reboot after successful verify + commit.
 */

#include <Arduino.h>

namespace lynx {
namespace ota {

enum class Result : uint8_t {
  OkReboot,      // image written; caller should ack then restart
  Ignored,       // already current / hw mismatch / empty nudge
  Error,         // download / hash / flash failure
};

struct Outcome {
  Result result;
  const char* error;  // short token for ack; never secrets
};

/**
 * Apply an `ota_nudge` payload JSON object.
 * Does not ack or reboot — caller acks, then ESP.restart() on OkReboot.
 */
Outcome handleNudge(const String& payloadJson);

}  // namespace ota
}  // namespace lynx
