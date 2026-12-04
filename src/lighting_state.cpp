#include "lighting_state.h"

#include "nvs_store.h"
#include "pwm_driver.h"

namespace lynx {
namespace lighting {
namespace {

LightingSnapshot g_snap{};
uint16_t g_presets[LYNX_PRESET_COUNT][LYNX_PWM_CHANNELS] = {{0}};
bool g_presetValid[LYNX_PRESET_COUNT] = {false};
bool g_fadeActive = false;
uint32_t g_fadeStartMs = 0;
uint16_t g_fadeDuration = 0;
uint16_t g_fadeFrom[LYNX_PWM_CHANNELS] = {0};
uint16_t g_fadeTo[LYNX_PWM_CHANNELS] = {0};

uint16_t applyMaster(uint16_t level, uint8_t master) {
  if (!g_snap.powerOn || master == 0) {
    return 0;
  }
  // level * master / 100, clamped
  uint32_t v = (uint32_t)level * (uint32_t)master;
  v /= 100;
  if (v > LYNX_CHANNEL_MAX) {
    v = LYNX_CHANNEL_MAX;
  }
  return (uint16_t)v;
}

void startFade(const uint16_t target[LYNX_PWM_CHANNELS], uint16_t fadeMs) {
  if (fadeMs == 0) {
    g_fadeActive = false;
    for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
      g_snap.channels[i] = target[i];
    }
    applyOutputs();
    return;
  }
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    g_fadeFrom[i] = pwm::getChannel(i);  // current driven output approx
    // Better: fade logical channels then apply master each frame.
    g_fadeFrom[i] = g_snap.channels[i];
    g_fadeTo[i] = target[i];
  }
  g_fadeDuration = fadeMs;
  g_fadeStartMs = millis();
  g_fadeActive = true;
}

}  // namespace

bool begin() {
  g_snap.powerOn = false;
  g_snap.master = LYNX_MASTER_MAX;
  g_snap.activePreset = -1;
  g_snap.fadeMs = LYNX_DEFAULT_FADE_MS;
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    g_snap.channels[i] = 0;
  }
  for (uint8_t p = 0; p < LYNX_PRESET_COUNT; ++p) {
    g_presetValid[p] = false;
    for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
      g_presets[p][i] = 0;
    }
  }
  return true;
}

void loop() {
  if (!g_fadeActive) {
    return;
  }
  const uint32_t elapsed = millis() - g_fadeStartMs;
  if (elapsed >= g_fadeDuration) {
    for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
      g_snap.channels[i] = g_fadeTo[i];
    }
    g_fadeActive = false;
    applyOutputs();
    persistLastState();
    return;
  }
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    const int32_t d = (int32_t)g_fadeTo[i] - (int32_t)g_fadeFrom[i];
    g_snap.channels[i] =
        (uint16_t)((int32_t)g_fadeFrom[i] + (d * (int32_t)elapsed) / (int32_t)g_fadeDuration);
  }
  applyOutputs();
}

const LightingSnapshot& snapshot() {
  return g_snap;
}

void setPower(bool on, bool withFade) {
  g_snap.powerOn = on;
  if (!on) {
    g_snap.activePreset = -1;
  }
  if (withFade) {
    // Fade to same logical channels but power gating changes applyOutputs.
    uint16_t target[LYNX_PWM_CHANNELS];
    for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
      target[i] = g_snap.channels[i];
    }
    startFade(target, g_snap.fadeMs);
  } else {
    applyOutputs();
  }
  persistLastState();
}

void setMaster(uint8_t percent, bool withFade) {
  if (percent > LYNX_MASTER_MAX) {
    percent = LYNX_MASTER_MAX;
  }
  g_snap.master = percent;
  (void)withFade;
  applyOutputs();
  persistLastState();
}

void setFadeMs(uint16_t ms) {
  g_snap.fadeMs = ms;
  persistLastState();
}

void setLevels(const uint16_t channels[LYNX_PWM_CHANNELS], bool withFade, int8_t activePreset) {
  uint16_t target[LYNX_PWM_CHANNELS];
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    uint16_t v = channels[i];
    if (v > LYNX_CHANNEL_MAX) {
      v = LYNX_CHANNEL_MAX;
    }
    target[i] = v;
  }
  g_snap.activePreset = activePreset;
  g_snap.powerOn = true;
  if (withFade) {
    startFade(target, g_snap.fadeMs);
  } else {
    for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
      g_snap.channels[i] = target[i];
    }
    applyOutputs();
    persistLastState();
  }
}

bool recallPreset(uint8_t slot, bool withFade) {
  if (slot < 1 || slot > LYNX_PRESET_COUNT) {
    return false;
  }
  const uint8_t idx = slot - 1;
  if (!g_presetValid[idx]) {
    // Empty preset → all zero but still "on" recall semantics for scaffold.
  }
  setLevels(g_presets[idx], withFade, (int8_t)slot);
  return true;
}

bool savePreset(uint8_t slot) {
  if (slot < 1 || slot > LYNX_PRESET_COUNT) {
    return false;
  }
  const uint8_t idx = slot - 1;
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    g_presets[idx][i] = g_snap.channels[i];
  }
  g_presetValid[idx] = true;
  g_snap.activePreset = (int8_t)slot;
  // TODO: persist preset bank to flash in a later milestone.
  return true;
}

void applyOutputs() {
  uint16_t driven[LYNX_PWM_CHANNELS];
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    driven[i] = applyMaster(g_snap.channels[i], g_snap.master);
  }
  if (!g_snap.powerOn) {
    pwm::allOff();
    return;
  }
  pwm::setAll(driven);
}

void persistLastState() {
  nvs::saveLastState(g_snap.channels, g_snap.master, g_snap.powerOn, g_snap.activePreset,
                     g_snap.fadeMs);
}

void restoreLastState() {
  uint16_t channels[LYNX_PWM_CHANNELS];
  uint8_t master = LYNX_MASTER_MAX;
  bool powerOn = false;
  int8_t activePreset = -1;
  uint16_t fadeMs = LYNX_DEFAULT_FADE_MS;
  nvs::loadLastState(channels, master, powerOn, activePreset, fadeMs);
  g_snap.master = master;
  g_snap.powerOn = powerOn;
  g_snap.activePreset = activePreset;
  g_snap.fadeMs = fadeMs;
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    g_snap.channels[i] = channels[i];
  }
  // Static restore only — no colour-cycle resume (architecture §7a).
  applyOutputs();
}

}  // namespace lighting
}  // namespace lynx
