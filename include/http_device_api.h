#pragma once
/**
 * MQTT-style HTTPS client (not a broker).
 * Logical topics lynx/{device_id}/state|cmd|lwt → Ace Host paths under api_base.
 *
 * Paths (relative to api_base, e.g. https://www.typhooneight.com/lynx_led):
 *   POST /api/device/state
 *   GET  /api/device/cmd?wait_ms=&limit=
 *   POST /api/device/cmd/ack
 *   POST /api/device/lwt
 *
 * Auth: Authorization: Bearer <device_token> + X-Device-Id.
 * Scaffold: builds JSON and documents calls; TLS/HTTP bodies are stubs until certs/creds exist.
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

/** POST full state snapshot (or heartbeat). Returns true on HTTP 2xx stub success path. */
bool postState(const LightingSnapshot& snap, bool heartbeat);

/** Short or long poll for one cmd. */
bool pollCmd(CmdResult& out, uint16_t waitMs = 0);

/** Optional ack after apply. */
bool postCmdAck(const String& commandId, const char* result /* ok|ignored|error */,
                const char* errorMsg = nullptr);

/** Graceful offline / LWT. */
bool postLwt(const char* reason = "shutdown");

}  // namespace http_api
}  // namespace lynx
