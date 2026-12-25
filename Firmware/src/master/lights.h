// Class Quiz - traffic light check-in (master side).
//
// Each student sets red (Stuck), amber (Not sure) or green (All good) on their
// remote whenever they like, and it stays until the teacher clears everyone.
// Anonymous: the master only shows how many of each, never who.

#pragma once
#include <stdint.h>
#include "common/protocol.h"
#include "common/radio.h"

void lightsClear();                          // everyone back to no colour (a new round)
uint8_t lightsCount(proto::Light colour);    // online remotes with this colour (NONE = not set)
uint16_t lightsChangeNo();                   // changes whenever a count may have changed

void lightsUpdate(uint32_t now);             // every loop(): sends LIGHTS when wanted
bool lightsHandle(const RadioPacket& p);     // LIGHT from a remote; true if it was one
void lightsOnPong(uint8_t id, const proto::PongMsg& m);
