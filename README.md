# Lynx LED 2026 — ESP8266 Firmware

16-channel LED dimmer firmware for **ESP8266** (PlatformIO / Arduino).  
Talks to the Ace Host app at `https://www.typhooneight.com/lynxdevices` using **MQTT-style HTTPS** (poll `cmd` / POST `state`) — **not** an MQTT broker.

Live API health: `https://www.typhooneight.com/lynxdevices/api/health`

Contracts (project docs, not in this repo):

- Architecture defaults (Ace Host PHP + MySQL; no Cloudflare / VPS / broker)
- Device identity & SoftAP claim (`§7.2` SoftAP handoff, `§8` NVS keys)
- MQTT-style HTTP API (`/api/device/state|cmd|lwt`)
- GitHub Releases OTA (`ota_nudge` + sha256)

On-device **colour-cycle** (`set_colour_cycle`) matches App colour-cycle: RGB/RGBW groups, palette lerp, stops on preset recall; power-restore uses last **static** levels only. **NRF24** is pin defines + stub init only.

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

`lynx::nrf24::beginStub()` parks CE/CSN/IRQ quietly (skips forcing CE when it shares GPIO0 with FLASH). No SPI radio stack in this release.

### Controls

| Control | Behaviour |
|---------|-----------|
| FLASH (GPIO0) hold ≥4s | Clear Wi‑Fi NVS, rapid onboard LED blink, restart → SoftAP |

---

## Features

| Area | Status |
|------|--------|
| PCA9685 @ `0x40` | Init + set channel / all-off |
| NRF24 | Pin map + stub init |
| SoftAP provision | `Lynx LED-{last4}` AP + captive HTML / JSON — **Wi‑Fi SSID+password only** (no token) |
| Wi‑Fi reset | FLASH ≥4s clears STA creds and restarts into SoftAP |
| Wi‑Fi STA | Connect from NVS after SoftAP (or local `secrets.h`) |
| NVS (EEPROM blob) | `serial`, `device_id`, `device_token`, `claim_secret`, Wi‑Fi, `api_base`, last static state |
| Lighting | OFF + **12 presets** + **master** (0..100) + **fade**; RGB/RGBW **colour-cycle**; power-restore = last **static** levels |
| HTTPS device API | BearSSL/`WiFiClientSecure`: POST state, GET cmd, POST cmd/ack, POST lwt |
| Cmd ops | `set_levels`, `recall_preset`, `set_master`, `set_power`, `set_fade`, `ping`, `ota_nudge`, `set_colour_cycle` |
| OTA | HTTPS pull of GitHub Release `.bin` (or `manifest.json`), **sha256 verify**, ESP8266 `Updater` flash |
| Auto OTA | Rate-limited poll of Ace Host `GET /api/device/ota/check` (pin/hold/force) or this product’s GitHub `releases/latest` manifest; SoftAP/offline skipped |
| Secrets | `include/secrets.example.h` only; `secrets.h` gitignored |

Default `api_base`: `https://www.typhooneight.com/lynxdevices`.

TLS: BearSSL with `setInsecure()` for v1 (ESP8266 RAM). Fingerprint / CertStore can replace this later.

---

## SoftAP Wi‑Fi provisioning (production)

SoftAP gets the device onto home Wi‑Fi. Claim/token binding is a separate later step (not the captive form).

### Boot behaviour

| NVS state | Behaviour |
|-----------|-----------|
| No `wifi_ssid` (factory / USB flash / after FLASH reset) | SoftAP stays up until PWA/browser POSTs credentials |
| Has SSID, STA OK | Normal HTTPS cmd/state loop |
| Has SSID, STA fails | SoftAP re-opens for re-provision |

### AP identity

- SSID: `Lynx LED-{last 4 of serial}` (product label + hyphen + uppercase last4; e.g. `Lynx LED-ABCD`)
- Fallback: first 4 hex of `device_id` (hyphens stripped), else chip id nibble
- IP: **`192.168.4.1`** (open AP, captive DNS redirects)
- Captive HTML scans nearby SSIDs for manual fallback

### HTTP API (captive / PWA)

Wi‑Fi setup needs **only** SSID + password. No device token or claim key — the homeowner does not have one at this step.

```http
POST http://192.168.4.1/
Content-Type: application/json

{
  "wifi_ssid": "home-ssid",
  "wifi_password": "…"
}
```

Also accepted: `POST /provision`. CORS `*` for SoftAP origin hops.  
Optional extras (ignored if absent): `device_id`, `device_token`, `api_base` — stored only when provided (e.g. later PWA claim handoff).

| Check | Result |
|-------|--------|
| `wifi_ssid` | **Required** |
| `device_token` / claim key | **Not required** for captive portal |
| `device_id` matches burned/NVS id | Only enforced when POST includes `device_id` and NVS already has one (`403 device_id_mismatch`) |
| Form submit | SSID + Wi‑Fi password only |
| Success | Stores Wi‑Fi (+ optional identity), restarts → STA |

`GET /` — captive HTML (SSID picker + Wi‑Fi password).  
`GET /status` — JSON `{ ap_ssid, serial, device_id, has_wifi, has_device_token, … }`.

### How to test SoftAP

1. Flash a board **without** `secrets.h` / without Wi‑Fi in NVS (or hold FLASH ≥4s to clear Wi‑Fi).
2. Serial monitor should print `[wifi] SoftAP portal started ssid=Lynx LED-….`
3. Join that AP; open `http://192.168.4.1/` (captive page may open automatically).
4. Pick home SSID, enter Wi‑Fi password, Save — or POST JSON:

```bash
# From a host connected to Lynx LED-XXXX:
curl -sS -X POST http://192.168.4.1/ \
  -H 'Content-Type: application/json' \
  -d '{"wifi_ssid":"YOUR_HOME_SSID","wifi_password":"YOUR_HOME_PASS"}'
```

5. Expect `{ "ok": true, "joining_sta": true, "restarting": true }`, then serial `[wifi] ok`.
6. Cloud auth / claim token is a **separate** later step (PWA or lab `secrets.h`); SoftAP only gets the device onto home Wi‑Fi.

---

## Flash from USB (first bring-up)

### 1. Provision identity on the server

```bash
BASE=https://www.typhooneight.com/lynxdevices/api

curl -sS -X POST "$BASE/admin/devices/register" \
  -H "Authorization: Bearer <SESSION>" -H 'Content-Type: application/json' \
  -d '{"serial":"LYNX-YOUR01","hw_revision":"esp8266-pwm-v1"}'
```

Homeowner path: SoftAP captive form → home Wi‑Fi only; claim/token is a later step.  
Lab shortcut: admin **issue-token** + `secrets.h` (skips SoftAP).

### 2. Build, flash, monitor (SoftAP path — no secrets)

```bash
pio run -e nodemcuv2
pio run -e nodemcuv2 -t upload
pio device monitor -b 115200
```

Optional: burn `provisioning_blob` (`device_id`, `claim_secret`, `api_base`, `serial`) into NVS from the flash station so SoftAP validates `device_id` and the AP SSID uses the sticker serial.

### 3. Local secrets (lab only — never commit)

```bash
cp include/secrets.example.h include/secrets.h
# edit LYNX_DEV_* …
# uncomment -D LYNX_HAVE_SECRETS in platformio.ini
```

---

## OTA (GitHub Releases + Ace Host)

Trust model (v1): **HTTPS + sha256**. No device-held GitHub token.

```bash
./scripts/package-release.sh 0.7.0
# → dist/lynx-led-esp8266-v0.7.0.bin + dist/manifest.json
```

Pushing a `v*` tag runs `.github/workflows/release-firmware.yml`.

Admin → OTA / Web Serial USB flash can pull the Release `.bin` + `manifest.json`.

### Auto GitHub OTA check

While STA is connected (never during SoftAP / offline), the device rate-limits an auto check (~2 min after join, then ~6 h / Ace Host `check_after_s`):

1. **Ace Host** `GET /api/device/ota/check` (device Bearer + `X-Device-Id`) when present — honors **hold**, **pin/force** target, or a mediated auto target.
2. Else **GitHub** `…/releases/latest/download/manifest.json` for `Typhooneight/Lynx-LED-2026-Firmware`.
3. If the selected version is applicable, reuses the same HTTPS + sha256 flash path as `ota_nudge`.

Admin pin/hold/force remains coordinated with Ace Host (`/lynxdevices` Admin → OTA). Manual `ota_nudge` cmds still work.

---

## Firmware call loop

```
no wifi_ssid (or FLASH reset)
  → SoftAP Lynx LED-**** @ 192.168.4.1
  → POST / form { wifi_ssid, wifi_password } only — no token/key
  → NVS store Wi‑Fi; restart → STA

STA up + device_token (from later claim / lab secrets)
  → POST /api/device/state  (online: true, firmware_version)
  loop:
      GET  /api/device/cmd?wait_ms=0
      if commands: apply → POST /api/device/cmd/ack → POST state
      else every ~30s: POST state { heartbeat: true }
      rate-limited: Auto OTA check (Ace Host policy or GitHub latest)
  graceful stop:
      POST /api/device/lwt { online: false }
```

Auth: `Authorization: Bearer <device_token>` + `X-Device-Id: <uuid>`.

Paths above are relative to `api_base` = `https://www.typhooneight.com/lynxdevices`.

---

## Layout

```
platformio.ini
include/          pins, config, wifi_manager, secrets.example.h, …
src/              main, wifi_manager (SoftAP+reset), nvs, https client, ota, ota_auto, pwm, nrf24 stub
scripts/          package-release.sh
.github/workflows release-firmware.yml (tag → Release assets)
```

---

## Non-goals

- MQTT broker client
- NRF24 remote protocol
- ed25519 signed images / private-repo download tokens on device
- Committing Wi‑Fi passwords or device tokens
- Full TLS trust store / cert pinning
