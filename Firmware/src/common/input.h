// Class Quiz - input layer. The ONLY code that reads the buttons and encoder.
// It debounces them and turns them into events; everything else just reads
// events with inputNext() and never calls digitalRead itself.
//
// Every board:  arcade button, rotary encoder (turn + push).
// Master only:  buttons 1-4 (built with -D HAS_TEACHER_BUTTONS, see platformio.ini).
//               The kids' remotes have no buttons 1-4, so they are never read.
//
// Events:
//   BTN_PRESS  a button was pressed (button = which)
//   ENC_LEFT   knob turned one click anticlockwise
//   ENC_RIGHT  knob turned one click clockwise
//   ENC_CLICK  knob pressed and released quickly
//   ENC_HOLD   knob held down for 1 s (sent once, while still held)

#pragma once
#include <stdint.h>

enum Button : uint8_t { BTN_1, BTN_2, BTN_3, BTN_4, BTN_ARCADE, NUM_BUTTONS };

enum class EventType : uint8_t { BTN_PRESS, ENC_LEFT, ENC_RIGHT, ENC_CLICK, ENC_HOLD };

struct InputEvent {
  EventType type;
  Button button;  // only for BTN_PRESS
};

void inputBegin();
void inputUpdate(uint32_t now);    // call every loop()
bool inputNext(InputEvent& out);   // true and fills `out` if an event is waiting
const char* buttonName(Button b);
const char* eventName(EventType t);
