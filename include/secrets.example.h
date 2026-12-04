#pragma once
/**
 * Copy to secrets.h for local STA smoke tests against Ace Host.
 * secrets.h is gitignored — never commit real Wi‑Fi or device tokens.
 *
 * SoftAP / claim flow is the production path (device-identity-contract.md §7.2).
 * Lab boards may skip SoftAP by defining Wi‑Fi + token here.
 *
 * Production / SoftAP checklist (no secrets.h required):
 *   1. Flash firmware; optional burn serial/device_id/claim_secret into NVS
 *   2. Device opens SoftAP Lynx-{last4 serial} @ http://192.168.4.1/
 *   3. Claim QR on PWA → PWA POSTs JSON to SoftAP (or use captive HTML form)
 *   4. Device stores Wi‑Fi + device_token + api_base, joins STA, POSTs state
 *
 * Lab secrets.h checklist:
 *   1. Admin register → claim / issue-token
 *   2. Fill LYNX_DEV_* below
 *   3. cp include/secrets.example.h include/secrets.h
 *   4. Enable -D LYNX_HAVE_SECRETS in platformio.ini
 *   5. pio run -e nodemcuv2 -t upload && pio device monitor -b 115200
 *
 * SoftAP POST JSON (same fields as PWA):
 *   { "wifi_ssid","wifi_password","device_id","device_token","api_base" }
 *
 * api_base must be the app root (no trailing slash), NOT .../api:
 *   https://www.typhooneight.com/lynx_led
 */

// #define LYNX_DEV_WIFI_SSID "your-ssid"
// #define LYNX_DEV_WIFI_PASS "your-password"
// #define LYNX_DEV_DEVICE_ID "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"
// #define LYNX_DEV_DEVICE_TOKEN "replace-with-provisioned-token"
// #define LYNX_DEV_API_BASE "https://www.typhooneight.com/lynx_led"
// #define LYNX_DEV_SERIAL "LYNX-SMOKE01"
