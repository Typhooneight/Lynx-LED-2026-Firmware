#include "nrf24_stub.h"

#include "pins.h"

namespace lynx {
namespace nrf24 {
namespace {

bool g_ready = false;

}  // namespace

bool beginStub() {
  // Drive control pins to a quiet idle; do not init SPI radio stack or RF protocol.
  // GPIO0 (NodeMCU FLASH button) is often shared with CE in early prototypes.
  // Keep FLASH usable for Wi‑Fi reset by not forcing CE when the pins overlap.
  if (LYNX_NRF24_CE != LYNX_FLASH_BUTTON_PIN) {
    pinMode(LYNX_NRF24_CE, OUTPUT);
    digitalWrite(LYNX_NRF24_CE, LOW);
  } else {
    pinMode(LYNX_NRF24_CE, INPUT_PULLUP);
  }

  pinMode(LYNX_NRF24_CSN, OUTPUT);
  digitalWrite(LYNX_NRF24_CSN, HIGH);

  pinMode(LYNX_NRF24_IRQ, INPUT_PULLUP);

  // MOSI/MISO/SCK left for future RF24 library use; unused in this release.
  (void)LYNX_NRF24_MOSI;
  (void)LYNX_NRF24_MISO;
  (void)LYNX_NRF24_SCK;

  g_ready = true;
  return true;
}

bool isStubReady() {
  return g_ready;
}

}  // namespace nrf24
}  // namespace lynx
