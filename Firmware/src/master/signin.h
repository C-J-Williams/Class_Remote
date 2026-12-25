// Class Quiz - which student is on which remote (master side).
//
// The teacher chooses a class (or none) and sends it: every remote gets the
// class's names and the student picks theirs. The first remote to claim a
// name gets it; a remote can let its name go and pick again (undo). Kept in
// RAM: if the master restarts, students choose again. Sending a class again
// (even the same one) starts the choosing afresh.

#pragma once
#include <stdint.h>
#include "common/protocol.h"
#include "common/radio.h"

void signinSetClass(int c, uint32_t now);   // a class from classes.h, or -1 = none (IDs)
int signinClass();                          // -1 = none
const char* signinClassName();              // "" = none
uint8_t signinCount();                      // names in the class
uint8_t signinSignedIn();                   // how many have picked their name
const char* signinNameOf(uint8_t id);       // nullptr = no name
// What to call remote `id` on screen: its student's name, else "ID 7".
// (A few rotating buffers, so two can be used in one printf.)
const char* signinLabel(uint8_t id);
bool signinNamesInUse();                    // a class is in: layouts allow for names

void signinUpdate(uint32_t now);            // every loop(): sends the list / claims when wanted
bool signinHandle(const RadioPacket& p, uint32_t now);  // CLAIM; true if it was one
void signinOnPong(uint8_t id, const proto::PongMsg& m);
