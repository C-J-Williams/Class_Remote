// Class Quiz - colour group names and colours, shared by master and remotes.
// Group numbers are 1..proto::MAX_GROUPS; 0 = not in a group.
// Every group shows its name as well as its colour, so colour-blind students
// aren't relying on colour alone.

#pragma once
#include <stdint.h>
#include "common/protocol.h"

struct GroupInfo {
  const char* name;
  uint8_t r, g, b;
};

// Index 0 = "no group". Order = the order groups are used (2 groups = red + blue).
static const GroupInfo GROUPS[proto::MAX_GROUPS + 1] = {
    {"NONE", 0, 0, 0},
    {"RED", 255, 0, 0},
    {"BLUE", 0, 80, 255},
    {"YELLOW", 255, 220, 0},
    {"GREEN", 0, 200, 0},
    {"PURPLE", 160, 0, 255},
    {"ORANGE", 255, 110, 0},
    {"WHITE", 255, 255, 255},
    {"PINK", 255, 80, 180},
};

inline const GroupInfo& groupInfo(uint8_t g) {
  return GROUPS[g <= proto::MAX_GROUPS ? g : 0];
}
