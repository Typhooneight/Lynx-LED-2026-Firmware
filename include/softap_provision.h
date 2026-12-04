#pragma once
/**
 * SoftAP Wi‑Fi + identity handoff (device-identity-contract.md §7.2).
 *
 * AP SSID: Lynx-{last 4 of serial} or Lynx-{short device_id} / chip fallback.
 * HTTP: http://192.168.4.1/
 *   GET  /           captive-friendly HTML form (manual browser fallback)
 *   GET  /status     JSON identity / provision state
 *   POST /           JSON { wifi_ssid, wifi_password, device_id, device_token, api_base }
 *   POST /provision  same as POST /
 *
 * Primary client: PWA JSON POST after claim. CORS enabled for SoftAP origin hops.
 */

#include <Arduino.h>

namespace lynx {
namespace softap {

enum class Mode {
  Idle,
  Listening,
  ProvisionAccepted,  // NVS written; caller should leave SoftAP → STA
  JoinedSta,          // SoftAP stopped; STA connect attempted
};

bool begin();
void loop();
Mode mode();

/** True while SoftAP HTTP server is accepting provision. */
bool isListening();

/**
 * Start SoftAP + captive DNS + HTTP if not already listening.
 * Returns false if SoftAP radio failed.
 */
bool startListening();

/** Tear down SoftAP / DNS / HTTP (after successful provision or STA success). */
void stop();

/** Build Lynx-{suffix} from NVS serial / device_id / chip id. */
String apSsid();

/**
 * After ProvisionAccepted: stop SoftAP, connect STA from NVS, return STA ok.
 * Sets mode to JoinedSta.
 */
bool leaveSoftApAndJoinSta(uint32_t timeoutMs = 25000);

}  // namespace softap
}  // namespace lynx
