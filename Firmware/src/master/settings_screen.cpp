#include "master/settings_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "common/settings.h"
#include "master/roster.h"

void settingsSendToClass(uint32_t now) {
  rosterSetFlags(calmMode() ? proto::FLAG_CALM : 0, now);
}

static void draw() {
  bool on = calmMode();
  lcd().fillRect(0, BODY_Y, SCREEN_W, BODY_END - BODY_Y, ST77XX_BLACK);

  displayText(16, BODY_Y + 20, "No flashing:", ST77XX_WHITE, 3);
  int x = 16 + textWidth("No flashing: ", 3);
  int w = textWidth("OFF", 3) + 16;
  lcd().fillRoundRect(x - 8, BODY_Y + 14, w, 36, 6, on ? ST77XX_GREEN : COL_DARK_GREY);
  displayTextInBox(x - 8, BODY_Y + 14, w, 36, on ? "ON" : "OFF", on ? ST77XX_BLACK : ST77XX_WHITE, 3);

  // size 2 text: 24 characters per line at most
  static const char* const ON_TEXT[] = {"Lights and screens stay", "steady on every remote:",
                                        "no pulsing or flashing.", ""};
  static const char* const OFF_TEXT[] = {"Gentle fades and pulses", "for dice and the picker.",
                                         "Turn ON if a student is", "sensitive to flashing."};
  const char* const* lines = on ? ON_TEXT : OFF_TEXT;
  for (int i = 0; i < 4; i++) displayText(16, BODY_Y + 70 + i * 24, lines[i], COL_HINT, 2);
}

static void enter(uint32_t) {
  draw();
  displayFooter("Click: change");
}

static void event(const InputEvent& ev, uint32_t now) {
  bool toggle = ev.type == EventType::ENC_CLICK ||
                (ev.type == EventType::BTN_PRESS && ev.button == BTN_ARCADE);
  if (!toggle) return;
  setCalmMode(!calmMode());  // saved in the master's flash
  settingsSendToClass(now);  // and every remote saves it too
  draw();
}

const Screen settingsScreen = {"SETTINGS", enter, event, nullptr};
