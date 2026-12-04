#include "pwm_driver.h"

#include <Adafruit_PWMServoDriver.h>
#include <Wire.h>

#include "config.h"

namespace lynx {
namespace pwm {
namespace {

Adafruit_PWMServoDriver g_driver(LYNX_PCA9685_ADDR);
uint16_t g_levels[LYNX_PWM_CHANNELS] = {0};
bool g_ok = false;

}  // namespace

bool begin() {
  Wire.begin(LYNX_I2C_SDA, LYNX_I2C_SCL);
  g_driver.begin();
  // Typical LED-friendly PWM frequency (~1 kHz). Tune with hardware.
  g_driver.setPWMFreq(1000);
  allOff();
  g_ok = true;
  return g_ok;
}

void setChannel(uint8_t ch, uint16_t value) {
  if (ch >= LYNX_PWM_CHANNELS) {
    return;
  }
  if (value > LYNX_CHANNEL_MAX) {
    value = LYNX_CHANNEL_MAX;
  }
  g_levels[ch] = value;
  if (!g_ok) {
    return;
  }
  // Adafruit API: setPWM(channel, on, off) — full off/on edge cases handled by library helpers.
  if (value == 0) {
    g_driver.setPWM(ch, 0, 4096);  // fully off
  } else if (value >= LYNX_CHANNEL_MAX) {
    g_driver.setPWM(ch, 4096, 0);  // fully on
  } else {
    g_driver.setPWM(ch, 0, value);
  }
}

void setAll(const uint16_t values[LYNX_PWM_CHANNELS]) {
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    setChannel(i, values[i]);
  }
}

void allOff() {
  for (uint8_t i = 0; i < LYNX_PWM_CHANNELS; ++i) {
    setChannel(i, 0);
  }
}

uint16_t getChannel(uint8_t ch) {
  if (ch >= LYNX_PWM_CHANNELS) {
    return 0;
  }
  return g_levels[ch];
}

}  // namespace pwm
}  // namespace lynx
