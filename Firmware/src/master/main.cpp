// Class Quiz - master firmware (teacher's unit: buttons 1-4, arcade, knob, LCD, LED)
//
// The radio and the list of remotes keep running whichever screen is showing.
// Screens: the menu (hold the knob to get back to it) and whatever it lists.

#include <Arduino.h>

#include "common/dice.h"
#include "common/display.h"
#include "common/input.h"
#include "common/led.h"
#include "common/menu.h"
#include "common/radio.h"
#include "common/settings.h"
#include "common/ui.h"
#include "master/check_screen.h"
#include "master/classes.h"
#include "master/help.h"
#include "master/help_screen.h"
#include "master/names_screen.h"
#include "master/signin.h"
#include "master/lights.h"
#include "master/class_screen.h"
#include "master/groups_screen.h"
#include "master/picker_screen.h"
#include "master/quiz.h"
#include "master/quiz_screen.h"
#include "master/settings_screen.h"
#include "master/roster.h"
#include "master/scores.h"
#include "master/scores_screen.h"

// ---- The master's menu: add new screens here ----
static const MenuItem MENU[] = {
    {"Class", &classScreen},
    {"Quiz", &quizScreen},
    {"Check", &checkScreen},
    {"Help", &helpScreen},
    {"Scores", &scoresScreen},
    {"Groups", &groupsScreen},
    {"Picker", &pickerScreen},
    {"Dice", &diceScreen},
    {"Names", &namesScreen},
    {"Settings", &settingsScreen},
};

// Screen off after this long with no buttons or knob (saves battery). Longer
// than the remotes': the teacher often watches answers come in.
static constexpr uint32_t SCREEN_OFF_MS = 10UL * 60 * 1000;

static bool radioOk = false;
static uint32_t sentUntil = 0;  // title bar shows "Sent!" until then

// Teacher buttons that send the whole class somewhere. Returns true if it used
// the event. Not on the Class screen, where buttons 1-4 are the LED colours.
//   BTN 1  send this screen to the class (Dice: the same dice; Picker: "Get ready!";
//          Help: everyone to their Help screen)
//   BTN 4  send the class to the waiting screen (talking / practice time);
//          4 again within 1.5 s: send the class to their menu instead
static bool sendToClass(const InputEvent& ev, uint32_t now) {
  if (ev.type != EventType::BTN_PRESS || uiCurrent() == &classScreen) return false;

  if (ev.button == BTN_1 && uiCurrent() == &diceScreen) {
    rosterSendScreen(proto::ScreenId::DICE, diceTypeIndex(), now);
  } else if (ev.button == BTN_1 && uiCurrent() == &pickerScreen) {
    rosterSendScreen(proto::ScreenId::PICKER, 0, now);
  } else if (ev.button == BTN_1 && uiCurrent() == &helpScreen) {
    rosterSendScreen(proto::ScreenId::HELP, 0, now);
  } else if (ev.button == BTN_4) {
    static uint32_t lastFourAt = 0;
    bool twice = lastFourAt && now - lastFourAt < 1500;
    rosterSendScreen(twice ? proto::ScreenId::MENU : proto::ScreenId::WAITING, 0, now);
    lastFourAt = twice ? 0 : (now ? now : 1);
  } else {
    return false;
  }
  sentUntil = now + 1500;
  return true;
}

// The ONLY place that sets the master's LED: a dim flicker while the dice
// roll, otherwise the class colour chosen on the Class screen.
static void updateLed(uint32_t now) {
  uint8_t r, g, b;
  if (!diceLed(now, r, g, b)) rosterClassColour(r, g, b);
  uint8_t cr, cg, cb;
  ledGet(cr, cg, cb);
  if (r != cr || g != cg || b != cb) ledSet(r, g, b);
}

void setup() {
  ledBegin();  // first, so the LED doesn't flash on at boot
  Serial.begin(115200);
  Serial.println("\n=== Class Quiz MASTER ===");
  settingsBegin();  // "No flashing" etc. from flash
  classesBegin();   // the class lists
  inputBegin();
  displayBegin();
  radioOk = radioBegin();
  if (radioOk) settingsSendToClass(millis());

  menuSetItems(MENU, sizeof(MENU) / sizeof(MENU[0]));
  uiSetScreenTimeout(SCREEN_OFF_MS);
  uiBegin(&menuScreen, &classScreen, millis());
  if (!radioOk) displayError("Radio failed to start");
}

void loop() {
  uint32_t now = millis();

  inputUpdate(now);
  InputEvent ev;
  while (inputNext(ev)) {
    if (!uiInputActive(now)) continue;  // it only woke the screen
    if (radioOk && sendToClass(ev, now)) continue;
    uiEvent(ev, now);
  }

  RadioPacket pkt;
  while (radioReceive(pkt)) {
    if (rosterHandle(pkt, now)) continue;
    if (quizHandle(pkt, now)) continue;
    if (lightsHandle(pkt)) continue;
    if (helpHandle(pkt, now)) continue;
    if (signinHandle(pkt, now)) continue;
  }

  if (radioOk) {
    rosterUpdate(now);
    scoresUpdate(now);
    quizUpdate(now);
    lightsUpdate(now);
    helpUpdate(now);
    signinUpdate(now);
    if ((int32_t)(now - sentUntil) < 0) {
      displaySetStatus("Sent!", ST77XX_CYAN);
    } else {
      char status[16];
      if (helpLen()) {  // someone is waiting for help: say so on every screen
        snprintf(status, sizeof(status), "Help: %u", helpLen());
        displaySetStatus(status, ST77XX_ORANGE);
      } else {
        snprintf(status, sizeof(status), "%u online", rosterOnlineCount());
        displaySetStatus(status, ST77XX_GREEN);
      }
    }
  } else {
    displaySetStatus("NO RADIO", ST77XX_RED);
  }
  uiUpdate(now);
  updateLed(now);
  namesUpdate(now);  // the Names web page (Wi-Fi only while that screen is open)

  // Leaving Check ends the check (the class sees the results); coming back starts afresh
  static const Screen* lastScreen = nullptr;
  if (lastScreen == &checkScreen && uiCurrent() != &checkScreen) quizLeaveCheck(now);
  lastScreen = uiCurrent();
}
