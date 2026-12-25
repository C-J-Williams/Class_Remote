// Class Quiz - master's "Picker" screen: pick a random remote or group.
//
//   Turn the knob      choose: Remote / Group (once groups are dealt) / Reset turns
//   Arcade or click    pick (or reset, on "Reset turns")
//   BTN 3              reset turns straight away (everyone can be picked again)
//
// Fair turns: nobody is picked twice until every online remote (or group)
// has had a turn, then it starts over. Already-picked remotes (or the
// remotes of already-picked groups) show grey.
// The grid runs a roulette that slows down and lands on the pick; the
// remotes show "Picking..." meanwhile, then who was picked.

#pragma once
#include "common/ui.h"

extern const Screen pickerScreen;
