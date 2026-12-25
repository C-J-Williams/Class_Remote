#include "common/settings.h"

#include <Preferences.h>  // part of the ESP32 Arduino core (flash storage)

static Preferences prefs;
static bool calm = false;

void settingsBegin() {
  prefs.begin("classquiz", false);
  calm = prefs.getBool("calm", false);
}

bool calmMode() { return calm; }

void setCalmMode(bool on) {
  if (on == calm) return;  // don't wear the flash with needless writes
  calm = on;
  prefs.putBool("calm", on);
}
