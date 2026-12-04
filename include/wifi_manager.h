#pragma once
/** STA + SoftAP captive Wi‑Fi provisioning and reset handling. */

#include <Arduino.h>

namespace lynx {
namespace wifi {

bool begin();
bool connectFromNvs(uint32_t timeoutMs = 20000);
bool isConnected();
void loop();
bool inSoftApMode();

/** SoftAP stub name helper: Lynx-{suffix}. */
String softApSsid(const String& serialOrShortId);

}  // namespace wifi
}  // namespace lynx
