// Class Quiz - remote side of the link to the master.
//
// Joining: at boot the remote has no ID. It broadcasts HELLO every 2-3 s until
// the master answers with an ASSIGN_ID carrying this remote's MAC. It then
// remembers its ID and the master's MAC, and stops sending HELLO.
//
// Staying in touch: the master PINGs every few seconds; the remote answers with
// a PONG (after a short random wait, so 30 remotes don't all answer at once).
// If the master reboots, the PONGs let it find this remote again.

#pragma once
#include <stdint.h>
#include "common/radio.h"

void linkBegin();                       // call once in setup(); starts the radio
void linkUpdate(uint32_t now);          // call every loop(); sends HELLO/PONG when due
bool linkHandle(const RadioPacket& p, uint32_t now);  // true if it was a link message

// True if the packet came from our master and is addressed to us (or to all).
// Modes should only act on packets that pass this.
bool linkIsForMe(const RadioPacket& p);

uint8_t linkId();
const uint8_t* linkMasterMac();         // for unicast sends to the master                       // proto::ID_NONE until the master gives one
bool linkHasMaster();                   // true once we've been given an ID
bool linkMasterHeard(uint32_t now);     // master heard from in the last 10 s
