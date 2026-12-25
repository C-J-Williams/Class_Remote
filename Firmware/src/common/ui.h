// Class Quiz - screens and switching between them.
//
// Each screen (menu, dice, class...) is a Screen: a title and up to three
// functions. Only the screen on show gets events and updates.
//
//   enter(now)       draw the whole body; called when the screen is shown
//   event(ev, now)   an input event (knob, buttons) while on show
//   update(now)      called every loop() while on show: animations, redraws
//
// Holding the knob down (ENC_HOLD) goes back to the menu from any screen,
// so screens never need a "Back" item.
//
// Screen saver: after uiSetScreenTimeout() ms with no input the backlight goes
// off (screens keep drawing underneath, so they're up to date when it comes
// back). Any input wakes it, and that input is ignored, so a press in the dark
// can't do anything by accident. uiWake() (e.g. the master sent a question)
// and uiShow() wake it too.
//
// Adding a screen: write enter/event/update in its own .cpp, declare
// `extern const Screen myScreen;` in its .h, add it to the menu in main.cpp.

#pragma once
#include <stdint.h>
#include "common/input.h"

struct Screen {
  const char* title;
  void (*enter)(uint32_t now);
  void (*event)(const InputEvent& ev, uint32_t now);
  void (*update)(uint32_t now);
};

void uiBegin(const Screen* menu, const Screen* first, uint32_t now);
void uiShow(const Screen* s, uint32_t now);
void uiEvent(const InputEvent& ev, uint32_t now);
void uiUpdate(uint32_t now);
const Screen* uiCurrent();

void uiSetScreenTimeout(uint32_t ms);  // 0 = never turn the screen off
// Call with every input event before using it. False: it only woke the
// screen (or came just after), so ignore it.
bool uiInputActive(uint32_t now);
void uiWake(uint32_t now);             // screen on, restart the timer
