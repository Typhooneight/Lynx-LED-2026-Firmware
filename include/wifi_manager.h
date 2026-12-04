#pragma once
/**
 * STA Wi‑Fi stubs. SoftAP provision handoff is outlined but not fully implemented
 * in this scaffold (see device-identity-contract.md §7.2).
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
