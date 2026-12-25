// Class Quiz - master's "Groups" screen: deal the online remotes into colour groups.
//
//   Turn the knob      choose how many groups (2-8, wraps round)
//   Arcade or click    deal (shuffled at random, sizes differ by at most 1).
//                      Press again for new groups.
//
// The grid shows each remote in the colour of the group it has confirmed.
// Remotes switched on after the deal are put in the smallest group.

#pragma once
#include "common/ui.h"

extern const Screen groupsScreen;
