/**
 * Lynx LED 2026 — ESP8266 firmware
 *
 * Transport: MQTT-style HTTPS to Ace Host (not a broker).
 *   POST {api_base}/api/device/state
 *   GET  {api_base}/api/device/cmd
 *   POST {api_base}/api/device/cmd/ack
 *   POST {api_base}/api/device/lwt
 *
 * Hardware: PCA9685 @ 0x40 (16 ch), NRF24 pin stubs only.
 */

#include <Arduino.h>
#include <ArduinoJson.h>

#include "config.h"
#include "http_device_api.h"
#include "lighting_state.h"
#include "nrf24_stub.h"
#include "nvs_store.h"
#include "ota_auto_check.h"
#include "ota_update.h"
#include "pwm_driver.h"
#include "wifi_manager.h"

#if defined(LYNX_HAVE_SECRETS)
#include "secrets.h"
#endif

namespace {

uint32_t g_lastHeartbeatMs = 0;
uint32_t g_lastPollMs = 0;
bool g_wasConnected = false;

void seedDevIdentityFromSecrets() {
#if defined(LYNX_HAVE_SECRETS)
#if defined(LYNX_DEV_DEVICE_ID)
  lynx::nvs::setDeviceId(LYNX_DEV_DEVICE_ID);
#endif
#if defined(LYNX_DEV_DEVICE_TOKEN)
  lynx::nvs::setDeviceToken(LYNX_DEV_DEVICE_TOKEN);
#endif
#if defined(LYNX_DEV_API_BASE)
  lynx::nvs::setApiBase(LYNX_DEV_API_BASE);
#else
  lynx::nvs::setApiBase(LYNX_DEFAULT_API_BASE);
#endif
#if defined(LYNX_DEV_SERIAL)
  lynx::nvs::setSerial(LYNX_DEV_SERIAL);
#endif
#if defined(LYNX_DEV_WIFI_SSID) && defined(LYNX_DEV_WIFI_PASS)
  lynx::nvs::setWifi(LYNX_DEV_WIFI_SSID, LYNX_DEV_WIFI_PASS);
#endif
  lynx::nvs::setOwnerBound(true);
#endif
}

void applyCommand(const lynx::http_api::CmdResult& cmd) {
  if (!cmd.hasCommand) {
    return;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, cmd.payloadJson);
  if (err && cmd.payloadJson.length() > 0) {
    lynx::http_api::postCmdAck(cmd.commandId, "error", "bad_payload");
    return;
  }

  const String& op = cmd.op;
  if (op == F("set_power")) {
    lynx::lighting::setPower(doc["power_on"] | false, true);
  } else if (op == F("set_master")) {
    lynx::lighting::setMaster((uint8_t)(doc["master"] | 0), true);
    if (!doc["fade_ms"].isNull()) {
      lynx::lighting::setFadeMs((uint16_t)doc["fade_ms"].as<int>());
    }
  } else if (op == F("set_fade")) {
    lynx::lighting::setFadeMs((uint16_t)(doc["fade_ms"] | LYNX_DEFAULT_FADE_MS));
  } else if (op == F("recall_preset")) {
    const uint8_t slot = (uint8_t)(doc["slot"] | 0);
    if (!doc["fade_ms"].isNull()) {
      lynx::lighting::setFadeMs((uint16_t)doc["fade_ms"].as<int>());
    }
    if (!lynx::lighting::recallPreset(slot, true)) {
      lynx::http_api::postCmdAck(cmd.commandId, "error", "bad_preset");
      return;
    }
  } else if (op == F("set_levels")) {
    if (!doc["fade_ms"].isNull()) {
      lynx::lighting::setFadeMs((uint16_t)doc["fade_ms"].as<int>());
    }
    if (!doc["master"].isNull()) {
      lynx::lighting::setMaster((uint8_t)doc["master"].as<int>(), false);
    }
    uint16_t channels[LYNX_PWM_CHANNELS] = {0};
    JsonArray arr = doc["channels"].as<JsonArray>();
    if (!arr.isNull()) {
      uint8_t i = 0;
      for (JsonVariant v : arr) {
        if (i >= LYNX_PWM_CHANNELS) {
          break;
        }
        channels[i++] = (uint16_t)v.as<int>();
      }
    }
    int8_t preset = -1;
    if (!doc["active_preset"].isNull()) {
      preset = (int8_t)doc["active_preset"].as<int>();
    }
    lynx::lighting::setLevels(channels, true, preset);
    if (!doc["power_on"].isNull()) {
      lynx::lighting::setPower(doc["power_on"].as<bool>(), false);
    }
  } else if (op == F("ping")) {
    // State POST below acts as reply.
  } else if (op == F("ota_nudge")) {
    const lynx::ota::Outcome ota = lynx::ota::handleNudge(cmd.payloadJson);
    if (ota.result == lynx::ota::Result::Ignored) {
      lynx::http_api::postCmdAck(cmd.commandId, "ignored", ota.error);
      return;
    }
    if (ota.result == lynx::ota::Result::Error) {
      Serial.printf("[ota] ack error=%s\n", ota.error ? ota.error : "?");
      lynx::http_api::postCmdAck(cmd.commandId, "error", ota.error);
      return;
    }
    // Verified image staged — ack before reboot so Ace Host sees completion.
    lynx::http_api::postCmdAck(cmd.commandId, "ok", nullptr);
    lynx::http_api::postLwt("reboot");
    delay(250);
    Serial.println(F("[ota] reboot into new firmware"));
    ESP.restart();
    return;
  } else if (op == F("set_colour_cycle")) {
    const lynx::lighting::ColourCycleOutcome cycle =
        lynx::lighting::applyColourCycle(doc.as<JsonObjectConst>());
    if (cycle.result == lynx::lighting::ColourCycleResult::Ignored) {
      lynx::http_api::postCmdAck(cmd.commandId, "ignored", cycle.error);
      return;
    }
    if (cycle.result == lynx::lighting::ColourCycleResult::Error) {
      lynx::http_api::postCmdAck(cmd.commandId, "error", cycle.error);
      return;
    }
  } else {
    lynx::http_api::postCmdAck(cmd.commandId, "ignored", nullptr);
    return;
  }

  lynx::http_api::postCmdAck(cmd.commandId, "ok", nullptr);
  lynx::http_api::postState(lynx::lighting::snapshot(), false);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println(F("Lynx LED 2026 firmware"));
  Serial.printf("fw=%s hw=%s\n", LYNX_FIRMWARE_VERSION, LYNX_HW_REVISION);

  lynx::nvs::begin();
  seedDevIdentityFromSecrets();

  lynx::pwm::begin();
  lynx::nrf24::beginStub();
  lynx::lighting::begin();
  lynx::lighting::restoreLastState();

  lynx::wifi::begin();
  const bool online = lynx::wifi::connectFromNvs();
  g_wasConnected = online;

  lynx::http_api::begin();
  lynx::ota_auto::begin();
  if (online) {
    lynx::http_api::postState(lynx::lighting::snapshot(), false);
    g_lastHeartbeatMs = millis();
  }

  Serial.println(F("setup complete — MQTT-style HTTPS → Ace Host; Auto OTA; NRF24 stub only"));
}

void loop() {
  lynx::wifi::loop();
  lynx::lighting::loop();

  const uint32_t now = millis();
  const bool connected = lynx::wifi::isConnected();

  if (g_wasConnected && !connected) {
    // Best-effort LWT if the radio briefly comes back; otherwise Ace Host TTL marks offline.
    Serial.println(F("[main] Wi‑Fi lost"));
  }
  if (!g_wasConnected && connected) {
    Serial.println(F("[main] Wi‑Fi restored — posting state"));
    lynx::http_api::postState(lynx::lighting::snapshot(), false);
    g_lastHeartbeatMs = now;
    g_lastPollMs = now;
  }
  g_wasConnected = connected;

  if (connected) {
    if (now - g_lastPollMs >= LYNX_CMD_POLL_MS) {
      g_lastPollMs = now;
      lynx::http_api::CmdResult cmd;
      if (lynx::http_api::pollCmd(cmd, LYNX_CMD_WAIT_MS) && cmd.hasCommand) {
        applyCommand(cmd);
      }
    }

    if (now - g_lastHeartbeatMs >= LYNX_HEARTBEAT_MS) {
      g_lastHeartbeatMs = now;
      lynx::http_api::postState(lynx::lighting::snapshot(), true);
    }

    // Rate-limited Auto GitHub OTA (SoftAP/offline skipped inside). Prefer Ace Host
    // pin/hold/force when available; else latest release for this product repo.
    const lynx::ota::Outcome autoOta = lynx::ota_auto::loopTick();
    if (autoOta.result == lynx::ota::Result::OkReboot) {
      lynx::http_api::postState(lynx::lighting::snapshot(), false);
      lynx::http_api::postLwt("reboot");
      delay(250);
      Serial.println(F("[ota-auto] reboot into new firmware"));
      ESP.restart();
    }
  }

  delay(10);
}
