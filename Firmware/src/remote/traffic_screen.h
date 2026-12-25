// Class Quiz - remote's traffic light check-in.
//
// The student picks red (Stuck), amber (Not sure) or green (All good) and can
// change it whenever they like. It stays until the teacher clears everyone,
// and the LED glows that colour gently meanwhile (never flashes). The master
// only sees how many of each, never who.

#pragma once
#include <stdint.h>
#include "common/protocol.h"
#include "common/ui.h"

extern const Screen trafficScreen;

void lightsReceive(const proto::LightsMsg& m);       // LIGHTS from the master
bool trafficLed(uint8_t& r, uint8_t& g, uint8_t& b);  // our colour, if one is set
