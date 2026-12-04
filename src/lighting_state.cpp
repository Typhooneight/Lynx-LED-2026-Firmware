#include "lighting_state.h"

#include "nvs_store.h"
#include "pwm_driver.h"

namespace lynx {
namespace lighting {
namespace {

constexpr uint8_t kMaxColourGroups = 8;
constexpr uint8_t kMaxPalette = 16;
constexpr uint8_t kMaxGroupIdLen = 32;
constexpr uint32_t kMinPeriodMs = 100;
constexpr uint32_t kMaxPeriodMs = 600000;

struct ColourGroup {
  bool used;
  char id[kMaxGroupIdLen + 1];
  uint8_t kindRgbw;  // 0 = rgb (3), 1 = rgbw (4)
  uint8_t channelCount;
  uint8_t channels[4];
  bool cycling;
  uint32_t periodMs;
  uint8_t paletteCount;
  uint16_t palette[kMaxPalette][4];
  uint32_t cycleStartMs;
};

LightingSnapshot g_snap{};
/** Last committed static levels — used for NVS power-restore and cycle stop. */
uint16_t g_staticChannels[LYNX_PWM_CHANNELS] = {0};
uint16_t g_presets[LYNX_PRESET_COUNT][LYNX_PWM_CHANNELS] = {{0}};
bool g_presetValid[LYNX_PRESET_COUNT] = {false};
bool g_fadeActive = false;
uint32_t g_fadeStartMs = 0;
uint16_t g_fadeDuration = 0;
uint16_t g_fadeFrom[LYNX_PWM_CHANNELS] = {0};
uint16_t g_fadeTo[LYNX_PWM_CHANNELS] = {0};
ColourGroup g_groups[kMaxColourGroups] = {};

uint16_t clampChannel(int v) {
  if (v < 0) {
    return 0;
  }
  if (v > LYNX_CHANNEL_MAX) {
    return LYNX_CHANNEL_MAX;
  }
  return (uint16_t)v;
}

uint16_t applyMaster(uint16_t level, uint8_t master) {
  if (!g_snap.powerOn || master == 0) {
    return 0;
  }
  uint32_t v = (uint32_t)level * (uint32_t)master;
  v /= 100;
  if (v > LYNX_CHANNEL_MAX) {
    v = LYNX_CHANNEL_MAX;
  }
  return (uint16_t)v;
}

void copyStaticFromSnap() {
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    g_staticChannels[i] = g_snap.channels[i];
  }
}

void copySnapFromStatic() {
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    g_snap.channels[i] = g_staticChannels[i];
  }
}

bool anyCycling() {
  for (uint8_t i = 0; i < kMaxColourGroups; ++i) {
    if (g_groups[i].used && g_groups[i].cycling) {
      return true;
    }
  }
  return false;
}

int findGroupIndex(const char* id) {
  if (!id || id[0] == '\0') {
    return -1;
  }
  for (uint8_t i = 0; i < kMaxColourGroups; ++i) {
    if (g_groups[i].used && strcmp(g_groups[i].id, id) == 0) {
      return (int)i;
    }
  }
  return -1;
}

int findFreeGroupSlot() {
  for (uint8_t i = 0; i < kMaxColourGroups; ++i) {
    if (!g_groups[i].used) {
      return (int)i;
    }
  }
  return -1;
}

void restoreGroupStatic(ColourGroup& g) {
  for (uint8_t c = 0; c < g.channelCount; ++c) {
    const uint8_t ch = g.channels[c];
    if (ch < LYNX_PWM_CHANNELS) {
      g_snap.channels[ch] = g_staticChannels[ch];
    }
  }
}

void stopGroupCycle(ColourGroup& g, bool restoreStaticLevels) {
  if (!g.cycling) {
    return;
  }
  g.cycling = false;
  g.periodMs = 0;
  if (restoreStaticLevels) {
    restoreGroupStatic(g);
  }
}

void stopAllInternal(bool restoreStaticLevels) {
  bool changed = false;
  for (uint8_t i = 0; i < kMaxColourGroups; ++i) {
    if (g_groups[i].used && g_groups[i].cycling) {
      stopGroupCycle(g_groups[i], restoreStaticLevels);
      changed = true;
    }
  }
  if (changed && restoreStaticLevels) {
    applyOutputs();
  }
}

void startFade(const uint16_t target[LYNX_PWM_CHANNELS], uint16_t fadeMs) {
  // Level fades and cycles fight for the same channels — cancel cycles first.
  stopAllInternal(false);

  if (fadeMs == 0) {
    g_fadeActive = false;
    for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
      g_snap.channels[i] = target[i];
      g_staticChannels[i] = target[i];
    }
    applyOutputs();
    return;
  }
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    g_fadeFrom[i] = g_snap.channels[i];
    g_fadeTo[i] = target[i];
  }
  g_fadeDuration = fadeMs;
  g_fadeStartMs = millis();
  g_fadeActive = true;
}

uint16_t lerpU16(uint16_t a, uint16_t b, uint32_t numer, uint32_t denom) {
  if (denom == 0) {
    return b;
  }
  const int32_t d = (int32_t)b - (int32_t)a;
  return (uint16_t)((int32_t)a + (d * (int32_t)numer) / (int32_t)denom);
}

void tickColourCycles() {
  if (!anyCycling() || !g_snap.powerOn) {
    return;
  }

  const uint32_t now = millis();
  bool dirty = false;

  for (uint8_t gi = 0; gi < kMaxColourGroups; ++gi) {
    ColourGroup& g = g_groups[gi];
    if (!g.used || !g.cycling || g.paletteCount == 0 || g.periodMs == 0) {
      continue;
    }

    const uint32_t elapsed = now - g.cycleStartMs;
    const uint32_t phaseMs = elapsed % g.periodMs;
    // Walk palette evenly across the period (wrap last→first).
    const uint32_t segment = g.periodMs / g.paletteCount;
    uint8_t i0;
    uint8_t i1;
    uint32_t local;
    uint32_t segLen;
    if (segment == 0) {
      i0 = 0;
      i1 = (g.paletteCount > 1) ? 1 : 0;
      local = phaseMs;
      segLen = g.periodMs;
    } else {
      i0 = (uint8_t)(phaseMs / segment);
      if (i0 >= g.paletteCount) {
        i0 = (uint8_t)(g.paletteCount - 1);
      }
      i1 = (uint8_t)((i0 + 1) % g.paletteCount);
      local = phaseMs - ((uint32_t)i0 * segment);
      segLen = segment;
    }

    for (uint8_t c = 0; c < g.channelCount; ++c) {
      const uint8_t ch = g.channels[c];
      if (ch >= LYNX_PWM_CHANNELS) {
        continue;
      }
      g_snap.channels[ch] = lerpU16(g.palette[i0][c], g.palette[i1][c], local, segLen);
    }
    dirty = true;
  }

  if (dirty) {
    applyOutputs();
  }
}

bool parseKind(const char* kind, uint8_t& outRgbw, uint8_t& outCount) {
  if (!kind) {
    return false;
  }
  if (strcmp(kind, "rgb") == 0) {
    outRgbw = 0;
    outCount = 3;
    return true;
  }
  if (strcmp(kind, "rgbw") == 0) {
    outRgbw = 1;
    outCount = 4;
    return true;
  }
  return false;
}

bool copyId(char* dest, size_t destLen, const char* src) {
  if (!src || src[0] == '\0' || destLen < 2) {
    return false;
  }
  size_t n = 0;
  while (src[n] != '\0' && n < destLen - 1) {
    const char c = src[n];
    const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                    c == '_' || c == '-';
    if (!ok) {
      return false;
    }
    dest[n] = c;
    ++n;
  }
  if (src[n] != '\0') {
    return false;  // truncated / too long
  }
  dest[n] = '\0';
  return n > 0;
}

}  // namespace

bool begin() {
  g_snap.powerOn = false;
  g_snap.master = LYNX_MASTER_MAX;
  g_snap.activePreset = -1;
  g_snap.fadeMs = LYNX_DEFAULT_FADE_MS;
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    g_snap.channels[i] = 0;
    g_staticChannels[i] = 0;
  }
  for (uint8_t p = 0; p < LYNX_PRESET_COUNT; ++p) {
    g_presetValid[p] = false;
    for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
      g_presets[p][i] = 0;
    }
  }
  for (uint8_t i = 0; i < kMaxColourGroups; ++i) {
    g_groups[i] = ColourGroup{};
  }
  return true;
}

void loop() {
  if (g_fadeActive) {
    const uint32_t elapsed = millis() - g_fadeStartMs;
    if (elapsed >= g_fadeDuration) {
      for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
        g_snap.channels[i] = g_fadeTo[i];
        g_staticChannels[i] = g_fadeTo[i];
      }
      g_fadeActive = false;
      applyOutputs();
      persistLastState();
    } else {
      for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
        const int32_t d = (int32_t)g_fadeTo[i] - (int32_t)g_fadeFrom[i];
        g_snap.channels[i] =
            (uint16_t)((int32_t)g_fadeFrom[i] + (d * (int32_t)elapsed) / (int32_t)g_fadeDuration);
      }
      applyOutputs();
    }
    return;  // finish fade before driving cycles
  }

  tickColourCycles();
}

const LightingSnapshot& snapshot() {
  return g_snap;
}

void setPower(bool on, bool withFade) {
  g_snap.powerOn = on;
  if (!on) {
    g_snap.activePreset = -1;
    // Architecture: power-off does not resume mid-cycle later.
    stopAllInternal(true);
  }
  if (withFade) {
    uint16_t target[LYNX_PWM_CHANNELS];
    for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
      target[i] = g_staticChannels[i];
    }
    // Re-align snap to static before fade so we don't bake mid-cycle into static.
    copySnapFromStatic();
    startFade(target, g_snap.fadeMs);
  } else {
    copySnapFromStatic();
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
    target[i] = clampChannel(channels[i]);
  }
  // New static levels supersede any running cycle.
  stopAllInternal(false);
  g_snap.activePreset = activePreset;
  g_snap.powerOn = true;
  if (withFade) {
    startFade(target, g_snap.fadeMs);
  } else {
    for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
      g_snap.channels[i] = target[i];
      g_staticChannels[i] = target[i];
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
  // App also enqueues explicit static stops; device stops locally before recall.
  stopAllInternal(false);
  setLevels(g_presets[idx], withFade, (int8_t)slot);
  return true;
}

bool savePreset(uint8_t slot) {
  if (slot < 1 || slot > LYNX_PRESET_COUNT) {
    return false;
  }
  const uint8_t idx = slot - 1;
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    g_presets[idx][i] = g_staticChannels[i];
  }
  g_presetValid[idx] = true;
  g_snap.activePreset = (int8_t)slot;
  return true;
}

ColourCycleOutcome applyColourCycle(JsonObjectConst payload) {
  ColourCycleOutcome out{ColourCycleResult::Error, "bad_payload"};
  if (payload.isNull()) {
    return out;
  }

  const char* groupId = payload["group_id"] | "";
  if (groupId[0] == '\0') {
    out.error = "missing_group_id";
    return out;
  }

  const char* mode = payload["mode"] | "";
  const bool wantCycle = (strcmp(mode, "cycle") == 0);
  const bool wantStatic = (strcmp(mode, "static") == 0);
  if (!wantCycle && !wantStatic) {
    out.error = "bad_mode";
    return out;
  }

  int idx = findGroupIndex(groupId);
  const bool hasKind = !payload["kind"].isNull();
  const bool hasChannels = payload["channels"].is<JsonArrayConst>();

  if (idx < 0) {
    if (!hasKind || !hasChannels) {
      out.result = ColourCycleResult::Ignored;
      out.error = "unknown_group";
      return out;
    }
    idx = findFreeGroupSlot();
    if (idx < 0) {
      out.error = "too_many_groups";
      return out;
    }
    ColourGroup& created = g_groups[idx];
    created = ColourGroup{};
    if (!copyId(created.id, sizeof(created.id), groupId)) {
      out.error = "bad_group_id";
      return out;
    }
    uint8_t kindRgbw = 0;
    uint8_t expected = 3;
    if (!parseKind(payload["kind"] | "", kindRgbw, expected)) {
      out.error = "bad_kind";
      return out;
    }
    JsonArrayConst chArr = payload["channels"].as<JsonArrayConst>();
    if (chArr.size() != expected) {
      out.error = "bad_channels";
      return out;
    }
    created.kindRgbw = kindRgbw;
    created.channelCount = expected;
    for (uint8_t c = 0; c < expected; ++c) {
      const int ch = chArr[c].as<int>();
      if (ch < 0 || ch >= LYNX_PWM_CHANNELS) {
        out.error = "bad_channels";
        return out;
      }
      created.channels[c] = (uint8_t)ch;
    }
    created.used = true;
  } else if (hasKind || hasChannels) {
    // Allow app to refresh kind/channels on an existing group.
    ColourGroup& g = g_groups[idx];
    if (hasKind) {
      uint8_t kindRgbw = 0;
      uint8_t expected = 3;
      if (!parseKind(payload["kind"] | "", kindRgbw, expected)) {
        out.error = "bad_kind";
        return out;
      }
      g.kindRgbw = kindRgbw;
      g.channelCount = expected;
    }
    if (hasChannels) {
      JsonArrayConst chArr = payload["channels"].as<JsonArrayConst>();
      if (chArr.size() != g.channelCount) {
        out.error = "bad_channels";
        return out;
      }
      for (uint8_t c = 0; c < g.channelCount; ++c) {
        const int ch = chArr[c].as<int>();
        if (ch < 0 || ch >= LYNX_PWM_CHANNELS) {
          out.error = "bad_channels";
          return out;
        }
        g.channels[c] = (uint8_t)ch;
      }
    }
  }

  ColourGroup& g = g_groups[idx];

  if (wantStatic) {
    stopGroupCycle(g, true);
    // Optional palette keep for SPA re-enable — store if provided.
    if (!payload["palette"].isNull() && payload["palette"].is<JsonArrayConst>()) {
      JsonArrayConst pal = payload["palette"].as<JsonArrayConst>();
      const uint8_t n = (uint8_t)min((size_t)kMaxPalette, pal.size());
      g.paletteCount = 0;
      for (uint8_t p = 0; p < n; ++p) {
        JsonArrayConst entry = pal[p].as<JsonArrayConst>();
        if (entry.isNull() || entry.size() != g.channelCount) {
          continue;
        }
        for (uint8_t c = 0; c < g.channelCount; ++c) {
          g.palette[g.paletteCount][c] = clampChannel(entry[c].as<int>());
        }
        for (uint8_t c = g.channelCount; c < 4; ++c) {
          g.palette[g.paletteCount][c] = 0;
        }
        g.paletteCount++;
      }
    }
    g.cycling = false;
    g.periodMs = 0;
    applyOutputs();
    // Static stop does not rewrite NVS channel snapshot beyond restored static.
    persistLastState();
    out.result = ColourCycleResult::Ok;
    out.error = nullptr;
    return out;
  }

  // mode == cycle
  if (payload["period_ms"].isNull()) {
    out.error = "missing_period_ms";
    return out;
  }
  const long period = payload["period_ms"].as<long>();
  if (period < (long)kMinPeriodMs || period > (long)kMaxPeriodMs) {
    out.error = "bad_period_ms";
    return out;
  }
  if (payload["palette"].isNull() || !payload["palette"].is<JsonArrayConst>()) {
    out.error = "missing_palette";
    return out;
  }
  JsonArrayConst pal = payload["palette"].as<JsonArrayConst>();
  if (pal.size() < 1) {
    out.error = "empty_palette";
    return out;
  }
  if (pal.size() > kMaxPalette) {
    out.error = "palette_too_long";
    return out;
  }

  g.paletteCount = 0;
  for (uint8_t p = 0; p < (uint8_t)pal.size(); ++p) {
    JsonArrayConst entry = pal[p].as<JsonArrayConst>();
    if (entry.isNull() || entry.size() != g.channelCount) {
      out.error = "bad_palette_entry";
      return out;
    }
    for (uint8_t c = 0; c < g.channelCount; ++c) {
      g.palette[p][c] = clampChannel(entry[c].as<int>());
    }
    for (uint8_t c = g.channelCount; c < 4; ++c) {
      g.palette[p][c] = 0;
    }
    g.paletteCount++;
  }

  // Cancel in-progress fade so cycle owns the outputs.
  g_fadeActive = false;
  // Capture current static baseline before animating (do not persist mid-cycle).
  if (!g.cycling) {
    copyStaticFromSnap();
  }
  g.periodMs = (uint32_t)period;
  g.cycling = true;
  g.cycleStartMs = millis();
  g_snap.activePreset = -1;
  g_snap.powerOn = true;

  // Apply first palette colour immediately.
  for (uint8_t c = 0; c < g.channelCount; ++c) {
    const uint8_t ch = g.channels[c];
    if (ch < LYNX_PWM_CHANNELS) {
      g_snap.channels[ch] = g.palette[0][c];
    }
  }
  applyOutputs();
  // Persist master/power/preset only — channels stay last static in NVS.
  persistLastState();

  out.result = ColourCycleResult::Ok;
  out.error = nullptr;
  return out;
}

void stopAllColourCycles(bool restoreStaticLevels) {
  stopAllInternal(restoreStaticLevels);
  if (restoreStaticLevels) {
    persistLastState();
  }
}

void appendColourGroups(JsonArray arr) {
  for (uint8_t i = 0; i < kMaxColourGroups; ++i) {
    const ColourGroup& g = g_groups[i];
    if (!g.used) {
      continue;
    }
    JsonObject obj = arr.add<JsonObject>();
    obj["id"] = g.id;
    obj["kind"] = (g.kindRgbw == 0) ? "rgb" : "rgbw";
    JsonArray ch = obj["channels"].to<JsonArray>();
    for (uint8_t c = 0; c < g.channelCount; ++c) {
      ch.add(g.channels[c]);
    }
    obj["mode"] = g.cycling ? "cycle" : "static";
    if (g.cycling) {
      obj["period_ms"] = g.periodMs;
    } else {
      obj["period_ms"] = nullptr;
    }
    if (g.paletteCount > 0) {
      JsonArray pal = obj["palette"].to<JsonArray>();
      for (uint8_t p = 0; p < g.paletteCount; ++p) {
        JsonArray entry = pal.add<JsonArray>();
        for (uint8_t c = 0; c < g.channelCount; ++c) {
          entry.add(g.palette[p][c]);
        }
      }
    } else {
      obj["palette"] = nullptr;
    }
  }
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
  // Always persist last static levels — never mid-cycle PWM values.
  nvs::saveLastState(g_staticChannels, g_snap.master, g_snap.powerOn, g_snap.activePreset,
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
    g_staticChannels[i] = channels[i];
  }
  // Groups stay static after reboot — do not resume mid-cycle (architecture §7a).
  for (uint8_t i = 0; i < kMaxColourGroups; ++i) {
    if (g_groups[i].used) {
      g_groups[i].cycling = false;
      g_groups[i].periodMs = 0;
    }
  }
  applyOutputs();
}

}  // namespace lighting
}  // namespace lynx
