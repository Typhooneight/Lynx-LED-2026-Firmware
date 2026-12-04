#pragma once
/**
 * Copy to secrets.h for local STA smoke tests against Ace Host.
 * secrets.h is gitignored — never commit real Wi‑Fi or device tokens.
 *
 * SoftAP / claim flow is the production path (device-identity-contract.md).
 *
 * Flash + Ace Host checklist:
 *   1. Admin register device → claim (or admin issue-token for lab smoke)
 *   2. Fill LYNX_DEV_* below from claim / issue-token response
 *   3. cp include/secrets.example.h include/secrets.h  (edit values)
 *   4. Enable -D LYNX_HAVE_SECRETS in platformio.ini build_flags
 *   5. pio run -e nodemcuv2 -t upload && pio device monitor -b 115200
 *
 * api_base must be the app root (no trailing slash), NOT .../api:
 *   https://www.typhooneight.com/lynx_led
 * Device routes become {api_base}/api/device/{state|cmd|ack|lwt}.
 */

// #define LYNX_DEV_WIFI_SSID "your-ssid"
// #define LYNX_DEV_WIFI_PASS "your-password"
// #define LYNX_DEV_DEVICE_ID "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"
// #define LYNX_DEV_DEVICE_TOKEN "replace-with-provisioned-token"
// #define LYNX_DEV_API_BASE "https://www.typhooneight.com/lynx_led"
// #define LYNX_DEV_SERIAL "LYNX-SMOKE01"
