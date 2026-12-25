#include "master/class_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "master/classes.h"
#include "master/id_grid.h"
#include "master/roster.h"
#include "master/signin.h"

static char drawnStatus[32];
static int choice = -2;  // the class the knob is on (-1 = no class); -2 = not set yet

// Next class with names in direction dir, through -1 (no class); wraps
static int nextClass(int from, int dir) {
  int c = from;
  for (int k = 0; k <= NUM_CLASSES; k++) {
    c += dir;
    if (c >= NUM_CLASSES) c = -1;
    if (c < -1) c = NUM_CLASSES - 1;
    if (c == -1 || classSize(c)) return c;
  }
  return -1;
}

static void setClassColour(uint8_t r, uint8_t g, uint8_t b, uint32_t now) {
  rosterSetColour(r, g, b, now);  // master's own LED follows it too (main.cpp)
  Serial.printf("class: colour %u,%u,%u sent to all\n", r, g, b);
}

// Each box shows the colour that remote says its LED is showing.
// A remote that has picked its name, with its LED off (black), shows dark
// green, so the teacher can see who still has to choose.
static GridCell cellFor(uint8_t id) {
  RemoteInfo info = rosterInfo(id);
  uint16_t fill = info.state == RemoteState::ONLINE ? gridColour(info.r, info.g, info.b)
                                                    : ST77XX_BLACK;
  if (info.state == RemoteState::ONLINE && fill == ST77XX_BLACK && signinNameOf(id)) fill = 0x0320;
  return {info.state, fill};
}

static void enter(uint32_t) {
  if (choice == -2 || (choice >= 0 && !classSize(choice))) choice = signinClass();
  gridReset();
  drawnStatus[0] = '\0';
  displayFooter("Turn:class Arcade:send");
}

static void event(const InputEvent& ev, uint32_t now) {
  if (ev.type == EventType::ENC_RIGHT || ev.type == EventType::ENC_LEFT) {
    choice = nextClass(choice, ev.type == EventType::ENC_RIGHT ? 1 : -1);
    return;
  }
  if (ev.type == EventType::ENC_CLICK) {
    rosterPingNow(now);
    return;
  }
  if (ev.type != EventType::BTN_PRESS) return;
  switch (ev.button) {
    case BTN_1: setClassColour(255, 0, 0, now); break;
    case BTN_2: setClassColour(0, 255, 0, now); break;
    case BTN_3: setClassColour(0, 0, 255, now); break;
    case BTN_4: setClassColour(0, 0, 0, now); break;
    case BTN_ARCADE:  // send the class: everyone picks their name
      signinSetClass(choice, now);
      rosterPingSoon(now);
      break;
    default: break;
  }
}

static void update(uint32_t) {
  // Top line: the class in, and how many have picked their name; or, while
  // the knob is on a different class, that one (not sent yet)
  char status[40];
  uint16_t colour = ST77XX_WHITE;
  if (choice != signinClass()) {
    snprintf(status, sizeof(status), "< %s >  Arcade: send",
             choice >= 0 ? className(choice) : "No class");
    colour = ST77XX_YELLOW;
  } else if (signinClass() >= 0) {
    snprintf(status, sizeof(status), "%s: %u/%u named  %u on", signinClassName(),
             signinSignedIn(), signinCount(), rosterOnlineCount());
    colour = ST77XX_GREEN;
  } else {
    snprintf(status, sizeof(status), "No class (IDs)  %u online", rosterOnlineCount());
  }
  char line[32];
  snprintf(line, sizeof(line), "%-26.26s", status);  // padded: wipes old text
  if (strcmp(line, drawnStatus) != 0) {
    displayText(8, BODY_Y + 8, line, colour, 2);
    strcpy(drawnStatus, line);
  }
  gridUpdate(cellFor);
}

const Screen classScreen = {"CLASS", enter, event, update};
