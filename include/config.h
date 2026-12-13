#pragma once
/**
 * Compile-time defaults. Runtime secrets / identity live in NVS (see nvs_store).
 * No Wi‑Fi passwords or device tokens here.
 */

#ifndef LYNX_FIRMWARE_VERSION
#define LYNX_FIRMWARE_VERSION "0.7.1"
#endif

#ifndef LYNX_HW_REVISION
#define LYNX_HW_REVISION "esp8266-pwm-v1"
#endif

/**
 * Product display label for provision discovery name:
 * SoftAP SSID = "{LYNX_PRODUCT_LABEL}-{last4 serial}" e.g. "Lynx LED-ABCD".
 * ESP8266 has no BLE; this SoftAP name is the advertised provision identity.
 * Future ESP32 BLE GAP should use the same format.
 */
#ifndef LYNX_PRODUCT_LABEL
#define LYNX_PRODUCT_LABEL "Lynx LED"
#endif

/** Default Ace Host API base (no trailing slash, no /api suffix). Overridable via SoftAP / NVS / secrets.h. */
#ifndef LYNX_DEFAULT_API_BASE
#define LYNX_DEFAULT_API_BASE "https://www.typhooneight.com/lynxdevices"
#endif

/**
 * This product’s public GitHub firmware repo (owner/name).
 * Auto OTA polls Releases here when Ace Host has no pin/hold/force target.
 */
#ifndef LYNX_FIRMWARE_GITHUB_OWNER
#define LYNX_FIRMWARE_GITHUB_OWNER "Typhooneight"
#endif
#ifndef LYNX_FIRMWARE_GITHUB_REPO
#define LYNX_FIRMWARE_GITHUB_REPO "Lynx-LED-2026-Firmware"
#endif

/** Payload schema version (mqtt-style-http-api.md). */
#define LYNX_API_PAYLOAD_V 1

/** Preset slots 1..12; OFF is power_on=false (not a preset index). */
#define LYNX_PRESET_COUNT 12

/** Default fade between presets / level changes (ms). */
#define LYNX_DEFAULT_FADE_MS 1000

/** Channel duty range (PCA9685 12-bit). */
#define LYNX_CHANNEL_MAX 4095

/** Master dimmer percent. */
#define LYNX_MASTER_MAX 100

/** Heartbeat interval while STA connected (ms) — API recommends ~30s. */
#define LYNX_HEARTBEAT_MS 30000

/** Short-poll interval for GET /api/device/cmd when idle (ms). */
#define LYNX_CMD_POLL_MS 2000

/** Long-poll wait_ms query (0 = short poll first; raise after Ace Host proves long-poll). */
#define LYNX_CMD_WAIT_MS 0

/** Delay after STA up before first Auto GitHub OTA check (ms). */
#ifndef LYNX_OTA_AUTO_FIRST_MS
#define LYNX_OTA_AUTO_FIRST_MS 120000
#endif

/** Success interval between Auto GitHub OTA checks (ms) — rate-limit. */
#ifndef LYNX_OTA_AUTO_INTERVAL_MS
#define LYNX_OTA_AUTO_INTERVAL_MS 21600000
#endif

/** Retry delay after a soft Auto OTA failure (ms). */
#ifndef LYNX_OTA_AUTO_RETRY_MS
#define LYNX_OTA_AUTO_RETRY_MS 3600000
#endif

/** Hold FLASH button this long to clear Wi‑Fi settings and reboot (ms). */
#define LYNX_WIFI_RESET_HOLD_MS 4000

/** Rapid onboard LED blink time before restart after Wi‑Fi reset (ms). */
#define LYNX_WIFI_RESET_SIGNAL_MS 1200
