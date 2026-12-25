// Class Quiz - remote's picker screen. Opens by itself when the master picks.
//
//   ready      "Get ready!" (the master sent the class here, or no pick yet)
//   spinning   "Picking..." while the master's roulette runs; LED fades round the rainbow
//   picked     flashing "PICKED!" and the LED flashes for 10 s, then the LED
//              goes back to its normal colour
//   not picked shows who was picked ("Remote 7" / "BLUE group")

#pragma once
#include <stdint.h>
#include "common/protocol.h"
#include "common/ui.h"

extern const Screen pickScreen;

void pickReady();  // "Get ready!" - clears an old result (master sent the class here)
void pickSpin(uint32_t now);
void pickResult(proto::PickKind kind, uint8_t value, bool me, uint32_t now);

// True while the pick is driving the LED (spinning or flashing); fills r,g,b.
bool pickLed(uint32_t now, uint8_t& r, uint8_t& g, uint8_t& b);
