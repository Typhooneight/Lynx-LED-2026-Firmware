#pragma once
/**
 * MQTT-style HTTPS client for Ace Host (not a broker).
 * Logical topics lynx/{device_id}/state|cmd|lwt → HTTPS paths under api_base.
 *
 * Paths (relative to api_base, e.g. https://www.typhooneight.com/lynxdevices):
 *   POST /api/device/state
 *   GET  /api/device/cmd?wait_ms=&limit=
 *   POST /api/device/cmd/ack
 *   POST /api/device/lwt
 *
 * Auth: Authorization: Bearer <device_token> + X-Device-Id
 *       (also sends X-Device-Token as firmware fallback).
 *
 * Transport: ESP8266 BearSSL via WiFiClientSecure.
 */

#include <Arduino.h>
#include "lighting_state.h"

namespace lynx {
namespace http_api {

struct CmdResult {
  bool hasCommand;
  String commandId;
  String op;
  String payloadJson;  // raw payload object or empty
};

bool begin();

/** POST full state snapshot (or heartbeat). True on HTTP 200/204. */
bool postState(const LightingSnapshot& snap, bool heartbeat);

/** Short or long poll for one cmd (wait_ms=0 preferred on Ace Host). */
bool pollCmd(CmdResult& out, uint16_t waitMs = 0);

/** Ack after local apply / ignore. */
bool postCmdAck(const String& commandId, const char* result /* ok|ignored|error */,
                const char* errorMsg = nullptr);

/** Graceful offline / LWT. */
bool postLwt(const char* reason = "shutdown");

}  // namespace http_api
}  // namespace lynx
