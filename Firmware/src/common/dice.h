// Class Quiz - dice screen (works on its own, no master needed).
//
//   Turn the knob      choose the dice: D6, 0-9, 1-10, D20, D100
//   Arcade or click    roll (the number flickers for a moment, then lands)
//   Hold the knob      back to the menu

#pragma once
#include "common/ui.h"

extern const Screen diceScreen;

// Which dice is chosen (index into the DICE list in dice.cpp). The master sends
// this with "send to class" so every remote opens the same dice.
uint8_t diceTypeIndex();
void diceSetType(uint8_t index);  // out-of-range index is ignored

// True while the dice are rolling: one dim white fade up and down for the LED
// (fills r,g,b). Peak brightness is LED_LEVEL in dice.cpp. Off in No flashing.
bool diceLed(uint32_t now, uint8_t& r, uint8_t& g, uint8_t& b);
