#pragma once
/**
 * Auto GitHub OTA check (LL-48).
 *
 * When STA is up (not SoftAP / offline), rate-limited:
 *   1. Prefer Ace Host GET /api/device/ota/check (pin / hold / force-target).
 *   2. Else poll this product’s GitHub Releases latest `manifest.json`.
 *   3. If a different/newer target is selected, HTTPS+sha256 OTA via ota::handleNudge.
 *
 * SoftAP and offline: no-op. Admin `ota_nudge` cmds still work independently.
 */

#include <Arduino.h>

#include "ota_update.h"

namespace lynx {
namespace ota_auto {

/** Call once from setup after Wi‑Fi / HTTP client init. */
void begin();

/**
 * Periodic tick from loop when STA may be up.
 * Returns OkReboot when an auto-applied image is staged (caller acks LWT + restart).
 * Otherwise Ignored (nothing to do / held / already current) or Error (transient).
 */
ota::Outcome loopTick();

}  // namespace ota_auto
}  // namespace lynx
