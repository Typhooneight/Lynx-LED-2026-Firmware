#pragma once
/**
 * OFF + 12 presets + master + fade + RGB/RGBW colour-cycle.
 * Power-restore uses last static levels (not mid colour-cycle).
 */

#include <Arduino.h>
#include <ArduinoJson.h>

#include "config.h"
#include "pins.h"

namespace lynx {

struct LightingSnapshot {
  bool powerOn;
  uint8_t master;           // 0..100
  int8_t activePreset;      // 1..12 or -1 / null equivalent
  uint16_t fadeMs;
  uint16_t channels[LYNX_PWM_CHANNELS];  // 0..4095 logical (pre-master)
};

namespace lighting {

enum class ColourCycleResult {
  Ok,
  Ignored,
  Error,
};

struct ColourCycleOutcome {
  ColourCycleResult result;
  const char* error;  // static C string; never a secret
};

bool begin();
void loop();

const LightingSnapshot& snapshot();

void setPower(bool on, bool withFade = true);
void setMaster(uint8_t percent, bool withFade = true);
void setFadeMs(uint16_t ms);
void setLevels(const uint16_t channels[LYNX_PWM_CHANNELS], bool withFade = true,
               int8_t activePreset = -1);

/** Recall preset slot 1..12. Stops all colour cycles first (architecture §7a). */
bool recallPreset(uint8_t slot /* 1..12 */, bool withFade = true);

/** Save current static levels into preset slot 1..12. */
bool savePreset(uint8_t slot);

/** Apply `set_colour_cycle` payload (group_id, kind, channels, mode, period_ms, palette). */
ColourCycleOutcome applyColourCycle(JsonObjectConst payload);

/** Force every group to static; optionally restore last-static channel levels. */
void stopAllColourCycles(bool restoreStaticLevels = true);

/** Serialize configured colour_groups into a state POST array. */
void appendColourGroups(JsonArray arr);

/** Apply snapshot to PWM (respects power_on + master). Stub fade: step or instant. */
void applyOutputs();

/** Persist last static state for NVS power-restore (never mid-cycle). */
void persistLastState();
void restoreLastState();

}  // namespace lighting
}  // namespace lynx
