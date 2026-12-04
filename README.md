# Lynx LED 2026 — ESP8266 Firmware

16-channel LED dimmer firmware for **ESP8266** (PlatformIO / Arduino).  
Talks to the Ace Host app at `https://www.typhooneight.com/lynx_led` using **MQTT-style HTTPS** (poll `cmd` / POST `state`) — **not** an MQTT broker.

Live API health: `https://www.typhooneight.com/lynx_led/api/health`

Contracts (project docs, not in this repo):

- Architecture defaults (Ace Host PHP + MySQL; no Cloudflare / VPS / broker)
- Device identity & SoftAP claim
- MQTT-style HTTP API (`/api/device/state|cmd|lwt`)
- GitHub Releases OTA (`ota_nudge` + sha256)

On-device **colour-cycle** (`set_colour_cycle`) matches App PR #9: RGB/RGBW groups, palette lerp, stops on preset recall; power-restore uses last **static** levels only. **NRF24** is pin defines + stub init only.

---

## Board & pins

| Target | Notes |
|--------|--------|
| Default env | `nodemcuv2` (ESP-12E / NodeMCU v2) in `platformio.ini` |
| PWM | Adafruit PCA9685 **PWM Servo Driver**, I2C address **`0x40`**, **16 channels**, duty **0..4095** |
| I2C | `SDA = D2` (GPIO4), `SCL = D1` (GPIO5) — change in `include/pins.h` if your PCB differs |

### NRF24L01 (stubs only)

| Signal | NodeMCU | GPIO |
|--------|---------|------|
| MOSI | D7 | 13 |
| MISO | D6 | 12 |
| SCK | D5 | 14 |
| CE | D3 | 0 |
| CSN | D8 | 15 |
| IRQ | D4 | 2 |

`lynx::nrf24::beginStub()` parks CE/CSN/IRQ quietly. No SPI radio stack in this release.

---

## Features

| Area | Status |
|------|--------|
| PCA9685 @ `0x40` | Init + set channel / all-off |
| NRF24 | Pin map + stub init |
| Wi‑Fi STA | Connect from NVS (or local `secrets.h`) |
| SoftAP captive portal | Auto-starts when Wi‑Fi creds are missing/failed; scans SSIDs and serves setup at `192.168.4.1` |
| Wi‑Fi reset | Hold FLASH button (GPIO0) ≥4s → clear Wi‑Fi settings, rapid onboard LED blink, restart |
| NVS (EEPROM blob) | `serial`, `device_id`, `device_token`, Wi‑Fi, `api_base`, last static state |
| Lighting | OFF + **12 presets** + **master** (0..100) + **fade**; RGB/RGBW **colour-cycle**; power-restore = last **static** levels (not mid-cycle) |
| HTTPS device API | BearSSL/`WiFiClientSecure`: POST state (incl. `colour_groups`), GET cmd, POST cmd/ack, POST lwt |
| Cmd ops | `set_levels`, `recall_preset`, `set_master`, `set_power`, `set_fade`, `ping`, `ota_nudge`, **`set_colour_cycle`** |
| OTA | HTTPS pull of GitHub Release `.bin` (or `manifest.json`), **sha256 verify**, ESP8266 `Updater` flash |
| Secrets | `include/secrets.example.h` only; `secrets.h` gitignored |

Default `api_base`: `https://www.typhooneight.com/lynx_led` (routes are `{api_base}/api/device/...`).

TLS: BearSSL with `setInsecure()` for v1 (ESP8266 RAM; Ace Host + GitHub CDN). Fingerprint / CertStore can replace this later.

---

## Flash from USB (first bring-up)

### 1. Provision identity on the server

Use the Ace Host admin/API (or claim QR flow) so the device has a `device_id` + long-lived `device_token`:

```bash
BASE=https://www.typhooneight.com/lynx_led/api

# Session login (admin), then:
curl -sS -X POST "$BASE/admin/devices/register" \
  -H "Authorization: Bearer <SESSION>" -H 'Content-Type: application/json' \
  -d '{"serial":"LYNX-YOUR01","hw_revision":"esp8266-pwm-v1"}'

curl -sS -X POST "$BASE/admin/devices/<DEVICE_ID>/issue-token" \
  -H "Authorization: Bearer <SESSION>" -H 'Content-Type: application/json' -d '{}'
```

Production path for homeowners: USB register → claim QR → SoftAP handoff of Wi‑Fi + token. Captive portal does not require manual device ID/token entry; it uses stored identity/token automatically.

### 2. Local secrets (never commit)

```bash
cp include/secrets.example.h include/secrets.h
```

Edit `include/secrets.h`:

```c
#define LYNX_DEV_WIFI_SSID "your-ssid"
#define LYNX_DEV_WIFI_PASS "your-password"
#define LYNX_DEV_DEVICE_ID "uuid-from-register"
#define LYNX_DEV_DEVICE_TOKEN "token-from-issue-token-or-claim"
#define LYNX_DEV_API_BASE "https://www.typhooneight.com/lynx_led"
```

In `platformio.ini`, uncomment:

```ini
-D LYNX_HAVE_SECRETS
```

### 3. Build, flash, monitor

```bash
pio run -e nodemcuv2
pio run -e nodemcuv2 -t upload
pio device monitor -b 115200
```

Serial should show Wi‑Fi OK, then `[http] POST …/api/device/state` → `200`/`204`, and periodic cmd polls / heartbeats. State includes `firmware_version`.

### 4. Smoke a lighting command

```bash
curl -sS -X POST "$BASE/admin/devices/<DEVICE_ID>/commands" \
  -H "Authorization: Bearer <SESSION>" -H 'Content-Type: application/json' \
  -d '{"op":"set_master","payload":{"master":60},"ttl_ms":120000}'
```

---

## OTA (GitHub Releases + Ace Host)

Trust model (v1): **HTTPS + sha256**. No device-held GitHub token (public releases). No ed25519 signing yet.

### Release packaging

Tag a version (or run locally):

```bash
./scripts/package-release.sh 0.3.1
# → dist/lynx-led-esp8266-v0.3.1.bin
# → dist/manifest.json   { version, sha256, url, min_hw }
```

Pushing a `v*` tag runs `.github/workflows/release-firmware.yml`, which builds with PlatformIO and attaches both assets to the GitHub Release.

Example `manifest.json`:

```json
{
  "version": "0.3.1",
  "sha256": "0123…abcd",
  "url": "https://github.com/Typhooneight/Lynx-LED-2026-Firmware/releases/download/v0.3.1/lynx-led-esp8266-v0.3.1.bin",
  "min_hw": "esp8266-pwm-v1"
}
```

### Ace Host Admin → OTA

1. Open Ace Host **Admin → OTA** (`/lynx_led/admin/ota`) or `POST /lynx_led/api/admin/ota/targets`.
2. Pin fleet / device target to the Release `manifest.json` URL (or paste version / bin URL / sha256).
3. PHP stores `ota_targets` and enqueues `ota_nudge` with `{ version, url, sha256, min_hw? }`.

### Device behaviour (`ota_nudge`)

1. Skip → ack `ignored` if already on `version`, or `min_hw` ≠ local `LYNX_HW_REVISION`.
2. If `url` ends with `manifest.json`, HTTPS GET the manifest and use its `url` / `sha256` / `version` / `min_hw`.
3. HTTPS GET the `.bin` (follows GitHub CDN redirects).
4. Stream into the ESP8266 OTA flash slot while computing **BearSSL SHA-256**.
5. On digest mismatch → discard staged image, ack `error` (`sha256_mismatch`), **do not** reboot.
6. On match → commit updater, ack `ok`, POST lwt `reboot`, `ESP.restart()`.
7. After boot, `POST /api/device/state` reports the new `firmware_version`.

Lab nudge without Admin UI:

```bash
curl -sS -X POST "$BASE/admin/devices/<DEVICE_ID>/commands" \
  -H "Authorization: Bearer <SESSION>" -H 'Content-Type: application/json' \
  -d '{
    "op":"ota_nudge",
    "payload":{
      "version":"0.3.1",
      "url":"https://github.com/Typhooneight/Lynx-LED-2026-Firmware/releases/download/v0.3.1/lynx-led-esp8266-v0.3.1.bin",
      "sha256":"<hex from manifest.json>",
      "min_hw":"esp8266-pwm-v1"
    },
    "ttl_ms":600000
  }'
```

---

## Firmware call loop

```
STA up + device_token
  → POST /api/device/state  (online: true, firmware_version)
  loop:
      GET  /api/device/cmd?wait_ms=0
      if commands: apply → POST /api/device/cmd/ack → POST state
         (ota_nudge: pull → sha256 → flash → ack → reboot)
      else every ~30s: POST state { heartbeat: true }
  graceful stop:
      POST /api/device/lwt { online: false }
```

Auth: `Authorization: Bearer <device_token>` + `X-Device-Id: <uuid>` (+ `X-Device-Token` fallback).

---

## Layout

```
platformio.ini
include/          pins, config, module headers, secrets.example.h, ota_update.h
src/              main, pwm, nrf24 stub, nvs, wifi, lighting, https client, ota
scripts/          package-release.sh
.github/workflows release-firmware.yml (tag → Release assets)
```

---

## Non-goals (this PR)

- MQTT broker client
- NRF24 remote protocol
- ed25519 signed images / private-repo download tokens on device
- Dual-slot A/B rollback UI beyond ESP8266 updater defaults
- Committing Wi‑Fi passwords or device tokens
- Full TLS trust store / cert pinning
