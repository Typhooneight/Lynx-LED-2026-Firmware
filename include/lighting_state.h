#pragma once
/**
 * OFF + 12 presets + master + fade stubs.
 * Power-restore uses last static levels (not mid colour-cycle).
 */

#include <Arduino.h>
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

bool begin();
void loop();

const LightingSnapshot& snapshot();

void setPower(bool on, bool withFade = true);
void setMaster(uint8_t percent, bool withFade = true);
void setFadeMs(uint16_t ms);
void setLevels(const uint16_t channels[LYNX_PWM_CHANNELS], bool withFade = true,
               int8_t activePreset = -1);

/** Recall preset slot 1..12. */
bool recallPreset(uint8_t slot /* 1..12 */, bool withFade = true);

/** Save current static levels into preset slot 1..12. */
bool savePreset(uint8_t slot);

/** Apply snapshot to PWM (respects power_on + master). Stub fade: step or instant. */
void applyOutputs();

/** Persist last static state for NVS power-restore. */
void persistLastState();
void restoreLastState();

}  // namespace lighting
}  // namespace lynx
