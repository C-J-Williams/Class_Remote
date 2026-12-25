// Class Quiz - help queue (master side).
//
// A student asks for help on their remote and joins the end of the queue (or
// leaves it again). The teacher picks who to go to ("on my way"): that remote
// shows "The teacher is coming" and leaves the queue; everyone moves up.
// Undo puts the last one back where they were. Not anonymous: the teacher
// needs to know who. Every PONG says whether the remote wants help, so a lost
// message is fixed on the next ping.

#pragma once
#include <stdint.h>
#include "common/protocol.h"
#include "common/radio.h"

uint8_t helpLen();                             // how many are waiting
uint8_t helpIdAt(uint8_t place);               // 0 = first in line
uint32_t helpWaitMs(uint8_t place, uint32_t now);
uint16_t helpChangeNo();                       // changes whenever the queue does
void helpServe(uint8_t place, uint32_t now);   // "on my way" to this one
bool helpUndo(uint32_t now);                   // put the last one back; false if none

void helpUpdate(uint32_t now);                 // every loop(): sends the queue when wanted
bool helpHandle(const RadioPacket& p, uint32_t now);  // HELP; true if it was one
void helpOnPong(uint8_t id, const proto::PongMsg& m, uint32_t now);
