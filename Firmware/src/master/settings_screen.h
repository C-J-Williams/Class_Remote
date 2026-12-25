// Class Quiz - master's "Settings" screen.
//
//   No flashing   ON: nothing pulses or flashes on any board (lights and screens
//                 change colour and stay steady). For a class with a student
//                 sensitive to flashing light. Saved in flash on every board.
//
//   Click or arcade  switch it on/off (sent to every remote straight away)

#pragma once
#include "common/ui.h"

extern const Screen settingsScreen;

// Call once at start-up, after the radio: tells the class the saved setting.
void settingsSendToClass(uint32_t now);
