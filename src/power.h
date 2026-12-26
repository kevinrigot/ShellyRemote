/**
 * Power helpers used by main.cpp:
 *  - battery voltage measurement
 *  - fast WiFi (re)connect with a timeout, caching channel + BSSID in RTC memory
 *  - going to deep sleep with the LED switched off
 */
#pragma once
#include <Arduino.h>
#include <ESP8266WiFi.h>

/////////////////////////////////////Battery Voltage//////////////////////////////////
// The Wemos D1 mini already has a 220k/100k divider on A0 (A0 full scale = 3.2V).
// Current hardware: external 22k/22k divider, calibrated full scale = 3.3 * 2.05 (~6.8V).
//   It draws ~95uA from the battery, even in deep sleep.
// Recommended hardware: remove both 22k resistors and put a single 130k between battery+ and A0.
//   Full scale = 1V * (130k + 220k + 100k) / 100k = 4.5V, and it only draws ~9uA.
//   Then build with -D VOLTAGE_FULL_SCALE=4.5
#ifndef VOLTAGE_FULL_SCALE
#define VOLTAGE_FULL_SCALE (3.3 * 2.05)
#endif
const float VOLTAGE_CUTOFF = 3.5;

float readBatteryVoltage(){
  float value = 0.0;
  for(unsigned int i = 0; i < 10; i++){
    value += analogRead(A0);
    delay(5);
  }
  value = value / 10.0;
  return value / 1024.0 * VOLTAGE_FULL_SCALE;
}

/////////////////////////////////////Deep sleep//////////////////////////////////
// Turn the LED off first: GPIOs can keep their level during deep sleep,
// a lit LED would drain the battery in days.
void goToSleep(uint8_t ledPin){
  digitalWrite(ledPin, LOW);
  ESP.deepSleep(0); // Sleep until the reset button is pressed
}

/////////////////////////////////////WiFi//////////////////////////////////
// Channel + BSSID of the last successful connection, kept in RTC memory
// (survives deep sleep and reset, not a power loss).
// Reconnecting with them skips the channel scan: ~0.5s instead of ~2-3s with the radio on.
struct WifiCache {
  uint32_t crc;
  uint8_t channel;
  uint8_t bssid[6];
  uint8_t padding; // rtcUserMemory works with 4 bytes blocks
};

const unsigned long WIFI_CACHED_TIMEOUT = 3000;  // Fall back to a normal connect after this
const unsigned long WIFI_TIMEOUT = 10000;        // Give up (and go to sleep) after this

uint32_t wifiCacheCrc(const WifiCache &cache){
  const uint8_t *data = (const uint8_t*)&cache + sizeof(cache.crc);
  size_t length = sizeof(cache) - sizeof(cache.crc);
  uint32_t crc = 0xffffffff;
  while(length--){
    crc ^= *data++;
    for(int i = 0; i < 8; i++){
      crc = (crc & 1) ? (crc >> 1) ^ 0xedb88320 : crc >> 1;
    }
  }
  return ~crc;
}

bool readWifiCache(WifiCache &cache){
  if(!ESP.rtcUserMemoryRead(0, (uint32_t*)&cache, sizeof(cache))) return false;
  return cache.crc == wifiCacheCrc(cache);
}

void writeWifiCache(){
  WifiCache cache = {};
  cache.channel = WiFi.channel();
  memcpy(cache.bssid, WiFi.BSSID(), 6);
  cache.crc = wifiCacheCrc(cache);
  ESP.rtcUserMemoryWrite(0, (uint32_t*)&cache, sizeof(cache));
}

void clearWifiCache(){
  WifiCache cache = {};
  ESP.rtcUserMemoryWrite(0, (uint32_t*)&cache, sizeof(cache)); // crc 0 never matches
}

// Returns false if no connection after WIFI_TIMEOUT. Blinks ledPin while connecting.
bool connectWifiFast(const char* ssid, const char* password, const char* localIp,
                     IPAddress gateway, IPAddress subnet, const char* hostname, uint8_t ledPin){
  WiFi.persistent(false); // Don't rewrite the credentials in flash at every wake up
  WiFi.mode(WIFI_STA);
  IPAddress ip;
  ip.fromString(localIp);
  WiFi.config(ip, gateway, subnet);
  WiFi.hostname(hostname);

  WifiCache cache;
  bool cached = readWifiCache(cache);
  if(cached){
    WiFi.begin(ssid, password, cache.channel, cache.bssid, true);
  }else{
    WiFi.begin(ssid, password);
  }

  unsigned long start = millis();
  unsigned long lastToggle = start;
  int led = LOW;
  while(WiFi.status() != WL_CONNECTED){
    unsigned long elapsed = millis() - start;
    if(elapsed > WIFI_TIMEOUT){
      clearWifiCache();
      return false;
    }
    if(cached && elapsed > WIFI_CACHED_TIMEOUT){
      // Access point changed channel, or another access point: do a normal connect
      cached = false;
      clearWifiCache();
      WiFi.disconnect();
      WiFi.begin(ssid, password);
    }
    if(millis() - lastToggle > 500){
      led = !led;
      digitalWrite(ledPin, led);
      lastToggle = millis();
    }
    delay(10);
  }
  writeWifiCache();
  return true;
}
