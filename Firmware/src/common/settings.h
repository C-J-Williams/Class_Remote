// Class Quiz - settings saved in the ESP32's flash, so they survive a restart.
//
// "No flashing" (calm mode): for classes with a student who is sensitive to
// flashing light (photosensitive epilepsy). When on, nothing pulses or flashes:
// LEDs and screens just change colour and stay steady.
// The teacher sets it on the master (Settings); the master sends it to every
// remote and resends it to any remote that reports a different setting.
// Each board keeps it in flash, so it is right from the moment it boots.

#pragma once

void settingsBegin();       // call once in setup(): load from flash
bool calmMode();            // true = "No flashing" is on
void setCalmMode(bool on);  // saves to flash (only if it changed)
