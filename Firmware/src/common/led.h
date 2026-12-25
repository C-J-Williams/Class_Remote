// Class Quiz - the RGB LED (common anode, pins in pins.h). Only this file drives it.

#pragma once
#include <stdint.h>

void ledBegin();                               // LED off
void ledSet(uint8_t r, uint8_t g, uint8_t b);  // 0-255 each, 0,0,0 = off
void ledGet(uint8_t& r, uint8_t& g, uint8_t& b);
