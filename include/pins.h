#pragma once
/**
 * Lynx LED 2026 — board pin map (NodeMCU / ESP-12E style labels).
 *
 * PWM: Adafruit PCA9685 PWM Servo Driver on I2C address 0x40.
 * NRF24L01: pin defines + stub init only (future remote; no protocol in this release).
 */

#include <Arduino.h>

// ---- I2C (PCA9685 @ 0x40) ----
// NodeMCU defaults: SDA = D2 (GPIO4), SCL = D1 (GPIO5)
#ifndef LYNX_I2C_SDA
#define LYNX_I2C_SDA D2
#endif
#ifndef LYNX_I2C_SCL
#define LYNX_I2C_SCL D1
#endif

#ifndef LYNX_PCA9685_ADDR
#define LYNX_PCA9685_ADDR 0x40
#endif

#define LYNX_PWM_CHANNELS 16

// ---- NRF24L01 (SPI + control) — stubs only ----
// Spec: MOSI D7, MISO D6, SCK D5, CE D3, CSN D8, IRQ D4
#ifndef LYNX_NRF24_MOSI
#define LYNX_NRF24_MOSI D7  // GPIO13
#endif
#ifndef LYNX_NRF24_MISO
#define LYNX_NRF24_MISO D6  // GPIO12
#endif
#ifndef LYNX_NRF24_SCK
#define LYNX_NRF24_SCK D5   // GPIO14
#endif
#ifndef LYNX_NRF24_CE
#define LYNX_NRF24_CE D3    // GPIO0
#endif
#ifndef LYNX_NRF24_CSN
#define LYNX_NRF24_CSN D8   // GPIO15
#endif
#ifndef LYNX_NRF24_IRQ
#define LYNX_NRF24_IRQ D4   // GPIO2
#endif

// ---- User controls / status ----
// Lolin/NodeMCU FLASH button is GPIO0 (active LOW).
#ifndef LYNX_FLASH_BUTTON_PIN
#define LYNX_FLASH_BUTTON_PIN D3  // GPIO0
#endif

// Onboard LED is usually GPIO2 (active LOW on ESP8266 boards).
#ifndef LYNX_STATUS_LED_PIN
#define LYNX_STATUS_LED_PIN LED_BUILTIN
#endif
