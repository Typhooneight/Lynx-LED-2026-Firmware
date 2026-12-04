#pragma once
/**
 * Adafruit PCA9685 PWM Servo Driver @ I2C 0x40 — 16 channels, 0..4095.
 */

#include <Arduino.h>
#include "pins.h"

namespace lynx {
namespace pwm {

bool begin();
void setChannel(uint8_t ch, uint16_t value);  // 0..4095
void setAll(const uint16_t values[LYNX_PWM_CHANNELS]);
void allOff();
uint16_t getChannel(uint8_t ch);

}  // namespace pwm
}  // namespace lynx
