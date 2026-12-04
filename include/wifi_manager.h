#pragma once
/**
 * STA Wi‑Fi. SoftAP provision handoff is outlined but not fully implemented
 * yet (see device-identity-contract.md §7.2); use secrets.h for lab STA.
 */

#include <Arduino.h>

namespace lynx {
namespace wifi {

bool begin();
bool connectFromNvs(uint32_t timeoutMs = 20000);
bool isConnected();
void loop();

/** SoftAP stub name helper: Lynx-{suffix}. */
String softApSsid(const String& serialOrShortId);

}  // namespace wifi
}  // namespace lynx
