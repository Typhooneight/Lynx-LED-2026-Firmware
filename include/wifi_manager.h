#pragma once
/**
 * STA + SoftAP captive Wi‑Fi provisioning (device-identity-contract.md §7.2)
 * and FLASH-button Wi‑Fi reset.
 */

#include <Arduino.h>

namespace lynx {
namespace wifi {

bool begin();

/** True when NVS (or secrets.h) has a non-empty STA SSID. */
bool hasStoredSsid();

bool connectFromNvs(uint32_t timeoutMs = 20000);
bool isConnected();
void loop();
bool inSoftApMode();

/** SoftAP name helper: Lynx-{suffix} (last 4 chars of serial / short id). */
String softApSsid(const String& serialOrShortId);

}  // namespace wifi
}  // namespace lynx
