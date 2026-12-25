// Class Quiz - remote's "Help" screen: ask the teacher for help.
//
// Arcade joins the help queue ("You're 3rd in line"); pressing again leaves
// it. When the teacher chooses this remote, it shows "The teacher is coming"
// (the master sends it here from any screen) and the LED glows white, so the
// teacher can see where to go: a slow gentle glow, or steady with No flashing.
// Arcade (or 2 minutes) ends it. While only waiting in line the LED is
// unchanged, so nobody is singled out.

#pragma once
#include <stdint.h>
#include "common/protocol.h"
#include "common/ui.h"

extern const Screen helpScreen;

void helpQueueReceive(const proto::HelpQueueMsg& m);           // HELP_QUEUE
void helpDoneReceive(const proto::HelpDoneMsg& m, uint32_t now);  // HELP_DONE (for us)
bool helpLed(uint32_t now, uint8_t& r, uint8_t& g, uint8_t& b);    // while the teacher is coming
