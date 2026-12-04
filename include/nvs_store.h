#pragma once
/**
 * Flash-backed key/value store (ESP8266 stand-in for "NVS").
 * Keys match device-identity-contract.md §8.
 *
 * EEPROM layout for identity + last static state. No secrets committed;
 * empty until SoftAP / USB / secrets.h provision.
 */

#include <Arduino.h>

namespace lynx {
namespace nvs {

bool begin();
void factoryResetKeepIdentity();

bool getSerial(String& out);
bool setSerial(const String& serial);

bool getDeviceId(String& out);
bool setDeviceId(const String& deviceId);

bool getDeviceToken(String& out);
bool setDeviceToken(const String& token);
void clearDeviceToken();

bool getClaimSecret(String& out);
bool setClaimSecret(const String& secret);
void clearClaimSecret();

bool getWifiSsid(String& out);
bool getWifiPass(String& out);
bool setWifi(const String& ssid, const String& pass);
void clearWifi();

bool getApiBase(String& out);
bool setApiBase(const String& base);

bool getOwnerBound();
void setOwnerBound(bool bound);

/** Last lighting snapshot for power-restore (static levels only). */
bool loadLastState(uint16_t channels[16], uint8_t& master, bool& powerOn,
                   int8_t& activePreset, uint16_t& fadeMs);
bool saveLastState(const uint16_t channels[16], uint8_t master, bool powerOn,
                   int8_t activePreset, uint16_t fadeMs);

}  // namespace nvs
}  // namespace lynx
