# Lynx LED 2026 — ESP8266 Firmware

16-channel LED dimmer firmware for **ESP8266** (PlatformIO / Arduino).  
Talks to the Ace Host app at `https://www.typhooneight.com/lynx_led` using **MQTT-style HTTPS** (poll `cmd` / POST `state`) — **not** an MQTT broker.

Live API health: `https://www.typhooneight.com/lynx_led/api/health`

Contracts (project docs, not in this repo):

- Architecture defaults (Ace Host PHP + MySQL; no Cloudflare / VPS / broker)
- Device identity & SoftAP claim
- MQTT-style HTTP API (`/api/device/state|cmd|lwt`)

**NRF24** is pin defines + stub init only (future remote; no RF protocol). SoftAP captive UI and GitHub OTA come later.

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
| NVS (EEPROM blob) | `serial`, `device_id`, `device_token`, Wi‑Fi, `api_base`, last static state |
| Lighting | OFF + **12 presets** + **master** (0..100) + **fade** stubs; power-restore = last **static** levels |
| HTTPS device API | Real BearSSL/`WiFiClientSecure` client: POST state, GET cmd (short poll), POST cmd/ack, POST lwt |
| Cmd ops | `set_levels`, `recall_preset`, `set_master`, `set_power`, `set_fade`, `ping`; `ota_nudge` / `set_colour_cycle` ack `ignored` |
| Secrets | `include/secrets.example.h` only; `secrets.h` gitignored |

Default `api_base`: `https://www.typhooneight.com/lynx_led` (routes are `{api_base}/api/device/...`).

TLS: BearSSL with `setInsecure()` for v1 (ESP8266 RAM; Ace Host Let’s Encrypt). Fingerprint / CertStore can replace this later.

---

## Flash and point at Ace Host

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

Production path for homeowners: USB register → claim QR → SoftAP handoff of Wi‑Fi + token (SoftAP UI not in this build — use `secrets.h` for lab boards).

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

Serial should show Wi‑Fi OK, then `[http] POST …/api/device/state` → `200`/`204`, and periodic cmd polls / heartbeats.

### 4. Smoke a command from Ace Host

```bash
curl -sS -X POST "$BASE/admin/devices/<DEVICE_ID>/commands" \
  -H "Authorization: Bearer <SESSION>" -H 'Content-Type: application/json' \
  -d '{"op":"set_master","payload":{"master":60},"ttl_ms":120000}'
```

Firmware short-polls `GET /api/device/cmd?wait_ms=0`, applies the op to local PWM/preset stubs, POSTs ack, then POSTs state.

---

## Firmware call loop

```
STA up + device_token
  → POST /api/device/state  (online: true)
  loop:
      GET  /api/device/cmd?wait_ms=0
      if commands: apply → POST /api/device/cmd/ack → POST state
      else every ~30s: POST state { heartbeat: true }
  graceful stop:
      POST /api/device/lwt { online: false }
```

Auth: `Authorization: Bearer <device_token>` + `X-Device-Id: <uuid>` (+ `X-Device-Token` fallback).

---

## Layout

```
platformio.ini
include/          pins, config, module headers, secrets.example.h
src/              main + pwm, nrf24 stub, nvs, wifi, lighting, https client
```

---

## Non-goals (this PR)

- MQTT broker client
- NRF24 remote protocol
- SoftAP captive portal UI
- GitHub OTA download/flash
- Committing Wi‑Fi passwords or device tokens
- Full TLS trust store / cert pinning
