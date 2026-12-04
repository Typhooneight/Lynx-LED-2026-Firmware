#pragma once
/**
 * NRF24L01 — pin defines in pins.h + stub init only.
 * Future remote lighting control is out of scope; no protocol / RF traffic here.
 */

#include <Arduino.h>

namespace lynx {
namespace nrf24 {

/** Configure CE/CSN/IRQ as GPIO; do not start SPI radio protocol. */
bool beginStub();

/** True after stub init; radio remains idle. */
bool isStubReady();

}  // namespace nrf24
}  // namespace lynx
