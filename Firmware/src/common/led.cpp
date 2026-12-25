#include "common/led.h"

#include <Arduino.h>

#include "common/pins.h"

static uint8_t curR = 0, curG = 0, curB = 0;

void ledBegin() {
  // Common anode: HIGH = off. Set before anything else so it doesn't flash at boot.
  const int ledPins[3] = {pins::LED_R, pins::LED_G, pins::LED_B};
  for (int pin : ledPins) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, HIGH);
  }
  ledSet(0, 0, 0);
}

void ledSet(uint8_t r, uint8_t g, uint8_t b) {
  curR = r;
  curG = g;
  curB = b;
  analogWrite(pins::LED_R, 255 - r);  // inverted: common anode
  analogWrite(pins::LED_G, 255 - g);
  analogWrite(pins::LED_B, 255 - b);
}

void ledGet(uint8_t& r, uint8_t& g, uint8_t& b) {
  r = curR;
  g = curG;
  b = curB;
}
