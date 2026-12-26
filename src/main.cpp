/**
 * Shelly Dimmer 2 remote: talks directly to the Shelly over HTTP, e.g.
 *   GET http://192.168.1.99/light/0?turn=on&brightness=72
 *
 *  - Voltage / debug messages go to Serial.
 *  - Hold the push button while the device boots (press reset) to stay awake
 *    (e.g. for debugging over Serial).
 */
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <RotaryEncoder.h>
#include <shelly-dimmer.h>
#include <power.h>

const boolean DEBUG = false;
const String APP_NAME = "ShellyDimmerRemoteRotary - " __FILE__;
const String APP_VERSION = "v1.0-" __DATE__ " " __TIME__;

/** Wifi config */
#if __has_include("secret.h")
#include "secret.h"
#else
#error "Missing src/secret.h: copy src/secret.h.example to src/secret.h and fill in your WiFi credentials"
#endif
#ifndef LOCAL_IP
#define LOCAL_IP "(LOCAL_IP not defined)"
#endif
#ifndef DEVICE_ID
#define DEVICE_ID "shelly_remote"
#endif
#ifndef SHELLY_URL
#define SHELLY_URL "http://192.168.1.99"
#endif
IPAddress gateway(192, 168, 1, 1);
IPAddress subnet(255, 255, 0, 0);

/** Pin config*/
#define PIN_IN1 D6
#define PIN_IN2 D5
#define PIN_LED D7
#define PIN_BUTTON D8

// Setup a RotaryEncoder with 2 steps per latch for the 2 signal input pins:
RotaryEncoder encoder(PIN_IN1, PIN_IN2, RotaryEncoder::LatchMode::TWO03);

/** Shelly dimmer config */
ShellyDimmer* shellyDimmerService = new ShellyDimmer(SHELLY_URL);

/** Config variables */
const unsigned long DEBOUNCE_TIME = 200;
const unsigned long DEBOUNCE_BUTTON_TIME = 2000;
const unsigned long TIMEOUT_BEFORE_SLEEP = 10000; // Awake time after the last action (WiFi stays on meanwhile)
const int MAX_BRIGHTNESS = 100;
const int MIN_BRIGHTNESS = 2;

/** Delay variables */
unsigned long startTime = 0;
unsigned long debounce = 0;
unsigned long debounceButton = 0;
unsigned long lastVoltageRead = 0;
unsigned long lastIsAlive = 0;

/** Other vars */
boolean isActive = false;
bool previousIsActive = false;
bool changeDetected = false;
int previousBrightness = 50;
static int pos = 0;
int previousPos = 0;
boolean deepSleepOn = true;
boolean deepSleepNow = false;

template <typename T> void debug(T message){
  if(DEBUG) Serial.print(message);
}
template <typename T> void debugln(T message){
  if(DEBUG) Serial.println(message);
}

void blink(int nbOfBlink){
  for(int i = 0; i < nbOfBlink; i++){
    digitalWrite(PIN_LED, !isActive);
    delay(50);
    digitalWrite(PIN_LED, isActive);
    delay(50);
  }
}

void connectWifi(){
  debug("Connection to ");
  debugln(WIFI_SSID);
  if(!connectWifiFast(WIFI_SSID, WIFI_PASSWORD, LOCAL_IP, gateway, subnet, DEVICE_ID, PIN_LED)){
    // No WiFi (router down?): don't keep the radio on, it would drain the battery in hours
    debugln("WiFi connection failed, going to sleep");
    goToSleep(PIN_LED);
  }
  debugln("WiFi connected");
  debugln(WiFi.localIP().toString());
  blink(2);
}

float readVoltage(){
  float voltage = readBatteryVoltage();
  debug("Current voltage: ");
  debug(voltage);
  debugln("V");
  return voltage;
}

// Encoder: polling missed steps while blink(), readVoltage() or the HTTP calls were blocking,
// so every pin change is captured by an interrupt.
// On ESP8266 an ISR and everything it calls must be in IRAM, and encoder.tick() is in flash
// (crash if it runs while WiFi accesses the flash). So the ISR only queues the pin states
// and processEncoder() feeds them to the library from loop().
const uint8_t ENCODER_QUEUE_SIZE = 64; // power of 2
volatile uint8_t encoderQueue[ENCODER_QUEUE_SIZE];
volatile uint8_t encoderHead = 0;
volatile uint8_t encoderTail = 0;

IRAM_ATTR void onEncoderChange(){
  uint32_t inputs = GPI; // Read both pins at once (D5 = GPIO14, D6 = GPIO12)
  uint8_t state = ((inputs >> PIN_IN1) & 1) | (((inputs >> PIN_IN2) & 1) << 1);
  uint8_t next = (encoderHead + 1) & (ENCODER_QUEUE_SIZE - 1);
  if(next != encoderTail){ // Drop the change if the queue is full
    encoderQueue[encoderHead] = state;
    encoderHead = next;
  }
}

void processEncoder(){
  while(encoderTail != encoderHead){
    uint8_t state = encoderQueue[encoderTail];
    encoder.tick(state & 1, state >> 1);
    encoderTail = (encoderTail + 1) & (ENCODER_QUEUE_SIZE - 1);
  }
}

// A reading this low means a wiring / measurement fault: the ESP can't run on such a battery
const float VOLTAGE_SENSE_FAULT = 2.5;

bool isBatteryLow(float voltage){
  if(voltage < VOLTAGE_SENSE_FAULT){
    debugln("Battery sense fault (check the resistor on A0), ignoring the cutoff");
    return false;
  }
  return voltage < VOLTAGE_CUTOFF;
}

int getNewBrightness(int previousBrightness, int changePos){
  if(changePos == 0) return previousBrightness;
  int brightnessChange;
  switch(abs(changePos)){
    case 1: case 2: brightnessChange = 2;  break;
    case 3: case 4: brightnessChange = 5;  break;
    case 5: case 6: brightnessChange = 15; break;
    case 7: case 8: brightnessChange = 30; break;
    default:        brightnessChange = 50; break;
  }
  if(changePos > 0){
    return min(previousBrightness + brightnessChange, MAX_BRIGHTNESS);
  }
  return max(previousBrightness - brightnessChange, MIN_BRIGHTNESS);
}

void setup() {
  Serial.begin(115200);
  debugln(APP_NAME);
  debugln(APP_VERSION);

  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_BUTTON, INPUT);
  pinMode(A0, INPUT);

  // Hold the push button during boot to disable deep sleep (debugging)
  if(digitalRead(PIN_BUTTON) == HIGH){
    deepSleepOn = false;
    debounceButton = millis(); // don't treat this press as a toggle
  }

  // Check the battery before turning WiFi on (no voltage sag, no energy wasted)
  if(isBatteryLow(readVoltage())){
    blink(4);
    goToSleep(PIN_LED);
  }
  lastVoltageRead = millis();

  attachInterrupt(digitalPinToInterrupt(PIN_IN1), onEncoderChange, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PIN_IN2), onEncoderChange, CHANGE);

  connectWifi();

  Status* current = shellyDimmerService->getCurrentStatus();
  if(current != NULL){
    isActive = current->isOn();
    previousBrightness = current->getBrightness();
    delete current;
  }
  previousIsActive = isActive;
  digitalWrite(PIN_LED, isActive ? HIGH : LOW);
  if(!deepSleepOn) blink(5);
}

void loop() {
  if(startTime == 0){
    startTime = millis();
  }

  //Is alive every 2 sec
  if(millis() - lastIsAlive > 2000){
    blink(1);
    lastIsAlive = millis();
  }

  //Read voltage every 10 sec (when deep sleep is disabled), cut off when battery is too low
  if(millis() - lastVoltageRead > 10000){
    if(isBatteryLow(readVoltage())){
      blink(4);
      deepSleepNow = true;
    }
    lastVoltageRead = millis();
  }

  processEncoder();
  int newPos = encoder.getPosition();
  if (pos != newPos) {
    debug("pos:");
    debug(newPos);
    debug(" dir:");
    debugln((int)(encoder.getDirection()));
    debounce = millis();
    changeDetected = true;
    pos = newPos;
  }

  //Do not listen button input if pushed recently (last 2sec)
  if(debounceButton + DEBOUNCE_BUTTON_TIME < millis()){
    if(digitalRead(PIN_BUTTON) == HIGH){
      debugln("Button pressed!");
      debounceButton = millis();
      isActive = !isActive;
      digitalWrite(PIN_LED, isActive ? HIGH : LOW);
    }
  }

  if((changeDetected && debounce + DEBOUNCE_TIME < millis()) || previousIsActive != isActive){
    changeDetected = false;
    previousBrightness = getNewBrightness(previousBrightness, newPos - previousPos);
    // GET <SHELLY_URL>/light/0?turn=on|off&brightness=<n>
    shellyDimmerService->sendAction(isActive, previousBrightness);
    if(previousBrightness == MAX_BRIGHTNESS || previousBrightness == MIN_BRIGHTNESS){
      blink(3);
    }
    previousPos = newPos;
    previousIsActive = isActive;
  }

  //go to deep sleep after xx sec of no action
  if(deepSleepNow || (deepSleepOn && max(max(debounce, debounceButton), startTime) + TIMEOUT_BEFORE_SLEEP < millis())){
    debugln("Deep sleep");
    goToSleep(PIN_LED);
  }

  delay(10); // Let the WiFi modem sleep between iterations
}
