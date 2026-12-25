// Class Quiz - the main menu. Turn the knob to choose, click (or arcade) to open.
// It stops at the first and last item (no wrapping); arrows show when there's more.
// Each board's main.cpp gives it its own list with menuSetItems().

#pragma once
#include <stdint.h>
#include "common/ui.h"

struct MenuItem {
  const char* label;
  const Screen* screen;
};

void menuSetItems(const MenuItem* items, uint8_t count);  // items must stay alive (use static/const)

extern const Screen menuScreen;

// The menu's scroll column (arrows + position bar) at the right-hand edge,
// for other scrolling lists to look the same. Rows should stop at
// MENU_SCROLL_X - 4. first = first row shown, rows = rows that fit.
constexpr int MENU_SCROLL_X = 320 - 26;
void menuDrawScroll(int top, int bottom, uint8_t first, uint8_t rows, uint8_t count);
