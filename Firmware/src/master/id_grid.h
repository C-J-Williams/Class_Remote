// Class Quiz - the master's grid of remote IDs (1..40), used by the Class and
// Groups screens. Each screen decides what each box looks like; the grid only
// redraws boxes that changed.

#pragma once
#include <stdint.h>
#include "master/roster.h"

struct GridCell {
  RemoteState state;  // NONE = grey outline, OFFLINE = orange, ONLINE = white
  uint16_t fill;      // box colour (RGB565), usually black unless ONLINE
};

void gridReset();                             // call in the screen's enter(): redraw all
void gridUpdate(GridCell (*cellFor)(uint8_t id));  // call in update(): redraw changes

// RGB565 colour for r,g,b (0-255 each)
uint16_t gridColour(uint8_t r, uint8_t g, uint8_t b);
