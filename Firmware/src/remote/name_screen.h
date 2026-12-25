// Class Quiz - remote's "Who are you?" screen: the student picks their name
// from the class the teacher sent. A name another remote has is greyed out
// (the knob skips it). After picking, "Hi Fred!"; pressing arcade there lets
// the name go and goes back to the list (picked the wrong one). Also in the
// menu as "My name".

#pragma once
#include <stdint.h>
#include "common/protocol.h"
#include "common/ui.h"

extern const Screen nameScreen;

void namesReceive(const proto::NamesMsg& m, uint32_t now);    // NAMES (a page)
void claimsReceive(const proto::ClaimsMsg& m, uint32_t now);  // CLAIMS
void namesTick(uint32_t now);                                 // resends our claim
const char* myName();                                         // nullptr = none
// What to call remote `id` on screen: its student's name, else "ID 7"
// (a few rotating buffers, so two can be used in one printf)
const char* remoteLabel(uint8_t id);
