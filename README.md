# Lynx LED 2026 — ESP8266 Firmware

16-channel LED dimmer firmware for **ESP8266** (PlatformIO / Arduino).  
Talks to the Ace Host app at `https://www.typhooneight.com/lynx_led` using **MQTT-style HTTPS** (poll `cmd` / POST `state`) — **not** an MQTT broker.

Contracts (project docs, not in this repo):

- Architecture defaults (Ace Host PHP + MySQL; no Cloudflare / VPS / broker)
- Device identity & SoftAP claim
- MQTT-style HTTP API (`/api/device/state|cmd|lwt`)

This PR is a **scaffold**: PWM + Wi‑Fi + NVS + presets/fade + HTTPS client stubs. SoftAP UI, OTA flash, and colour-cycle polish come later. **NRF24 is pin defines + stub init only** (future remote; no RF protocol).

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

`lynx::nrf24::beginStub()` parks CE/CSN/IRQ quietly. No SPI radio stack, pairing, or product protocol in this release.

---

## Features in this scaffold

| Area | Status |
|------|--------|
| PCA9685 @ `0x40` | Init + set channel / all-off |
| NRF24 | Pin map + stub init |
| Wi‑Fi STA | Connect from NVS (or local `secrets.h`) |
| NVS (EEPROM blob) | `serial`, `device_id`, `device_token`, Wi‑Fi, `api_base`, last static state |
| Lighting | OFF + **12 presets** + **master** (0..100) + **fade** stubs; power-restore = last **static** levels |
| HTTPS device API | POST state, GET cmd poll, POST cmd/ack, POST lwt — JSON shapes per HTTP API doc |
| Secrets | `include/secrets.example.h` only; `secrets.h` gitignored |

Default `api_base`: `https://www.typhooneight.com/lynx_led`.

---

## Build

```bash
# Install PlatformIO Core, then:
pio run -e nodemcuv2
pio run -e nodemcuv2 -t upload
pio device monitor -b 115200
```

Optional local STA smoke test (do **not** commit):

```bash
cp include/secrets.example.h include/secrets.h
# edit SSID / token / device_id
# add -D LYNX_HAVE_SECRETS to build_flags in platformio.ini
```

Production path: USB register → claim QR → SoftAP handoff of Wi‑Fi + `device_token` (see identity contract). SoftAP HTTP server is **not** implemented in this scaffold.

---

## Firmware call loop (reference)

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

Auth: `Authorization: Bearer <device_token>` + `X-Device-Id: <uuid>`.

TLS: scaffold uses `WiFiClientSecure::setInsecure()` until a CA/fingerprint policy is locked for Ace Host Let’s Encrypt.

---

## Layout

```
platformio.ini
include/          pins, config, module headers, secrets.example.h
src/              main + stubs (pwm, nrf24, nvs, wifi, lighting, http)
```

---

## Non-goals (this PR)

- MQTT broker client
- NRF24 remote protocol
- SoftAP captive portal UI
- GitHub OTA download/flash
- Committing Wi‑Fi passwords or device tokens
