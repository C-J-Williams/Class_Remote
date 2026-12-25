// Class Quiz - master's "Class" screen: every remote's ID in a grid, the
// class that's in (student names), and buttons to colour all the remotes.
//
//   Turn the knob   choose a class (or "(no class)": IDs only)
//   ARCADE          send that class: every remote asks "Who are you?"
//                   (sending it again starts the choosing afresh)
//   Click           ping now
//   BTN 1 red   BTN 2 green   BTN 3 blue   BTN 4 off
//
//   grey outline   = ID not used
//   orange outline = remote known but offline
//   filled box     = online, filled with the colour its LED is showing
//   white dot      = has picked its name

#pragma once
#include "common/ui.h"

extern const Screen classScreen;
