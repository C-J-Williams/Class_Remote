#include "remote/help_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "common/radio.h"
#include "common/settings.h"
#include "remote/class_state.h"
#include "remote/link.h"

using namespace proto;

static int place = -1;             // our place in the queue (0 = first), -1 = not in it
static bool coming = false;        // the teacher is on the way
static uint32_t comingAt = 0;
static constexpr uint32_t COMING_MS = 2UL * 60 * 1000;  // then back to "Need help?"
static bool needDraw = true;

static void sendHelp() {
  HelpMsg m = {};
  m.hdr.type = MsgType::HELP;
  m.hdr.remoteId = linkId();
  m.want = classState.helpWant;
  m.req = classState.helpReq;
  radioSend(linkMasterMac(), m);  // unicast; every PONG carries it too
}

static const char* ordinal(int n) {
  static char buf[8];
  const char* end = "th";
  if (n % 100 < 11 || n % 100 > 13) {
    if (n % 10 == 1) end = "st";
    else if (n % 10 == 2) end = "nd";
    else if (n % 10 == 3) end = "rd";
  }
  snprintf(buf, sizeof(buf), "%d%s", n, end);
  return buf;
}

static void draw() {
  lcd().fillRect(0, BODY_Y, SCREEN_W, BODY_END - BODY_Y, ST77XX_BLACK);
  if (coming) {
    displayTextInBox(0, BODY_Y + 24, SCREEN_W, 40, "The teacher", ST77XX_GREEN, 4);
    displayTextInBox(0, BODY_Y + 72, SCREEN_W, 40, "is coming", ST77XX_GREEN, 4);
    displayFooter("Arcade: done, thanks");
  } else if (classState.helpWant) {
    char buf[24];
    if (place == 0) {
      displayTextInBox(0, BODY_Y + 20, SCREEN_W, 40, "You're next!", ST77XX_YELLOW, 4);
    } else if (place > 0) {
      snprintf(buf, sizeof(buf), "You're %s", ordinal(place + 1));
      displayTextInBox(0, BODY_Y + 20, SCREEN_W, 40, buf, ST77XX_YELLOW, 4);
      displayTextInBox(0, BODY_Y + 66, SCREEN_W, 30, "in line", ST77XX_YELLOW, 3);
    } else {
      displayTextInBox(0, BODY_Y + 30, SCREEN_W, 40, "Asking...", ST77XX_CYAN, 4);
    }
    displayTextInBox(0, BODY_Y + 120, SCREEN_W, 24, "Keep trying meanwhile", COL_HINT, 2);
    displayFooter("Arcade: leave the queue");
  } else {
    displayTextInBox(0, BODY_Y + 30, SCREEN_W, 50, "Need help?", ST77XX_WHITE, 4);
    displayTextInBox(0, BODY_Y + 100, SCREEN_W, 30, "Press to join the queue", COL_HINT, 2);
    displayFooter("Arcade: ask the teacher");
  }
}

static void enter(uint32_t) { needDraw = true; }

static void event(const InputEvent& ev, uint32_t) {
  bool press = ev.type == EventType::ENC_CLICK ||
               (ev.type == EventType::BTN_PRESS && ev.button == BTN_ARCADE);
  if (!press) return;
  if (coming) {  // the teacher is here: LED off, back to "Need help?"
    coming = false;
    needDraw = true;
    return;
  }
  if (classState.helpWant) {
    classState.helpWant = 0;  // never mind
    place = -1;
  } else {
    // A new request: its number goes up (random start, never 0)
    uint8_t r = classState.helpReq ? classState.helpReq + 1 : (uint8_t)random(1, 256);
    classState.helpReq = r ? r : 1;
    classState.helpWant = 1;
    coming = false;
  }
  sendHelp();
  needDraw = true;
}

static void update(uint32_t now) {
  if (coming && now - comingAt >= COMING_MS) {
    coming = false;
    needDraw = true;
  }
  if (!needDraw) return;
  needDraw = false;
  draw();
}

void helpQueueReceive(const HelpQueueMsg& m) {
  classState.helpQueueNo = m.queueNo;
  int p = -1;
  uint8_t me = linkId();
  for (uint8_t i = 0; i < m.len && i < MAX_REMOTES; i++)
    if (m.ids[i] == me) p = i;
  if (p != place) {
    place = p;
    needDraw = true;
  }
}

void helpDoneReceive(const HelpDoneMsg& m, uint32_t now) {
  if (m.req != classState.helpReq) return;  // an old request
  if (m.coming) {
    if (!classState.helpWant && coming) return;  // a resend we already have
    classState.helpWant = 0;
    place = -1;
    coming = true;
    comingAt = now;
    Serial.println("help: the teacher is coming");
    if (uiCurrent() != &helpScreen) uiShow(&helpScreen, now);
  } else {
    if (classState.helpWant) return;
    classState.helpWant = 1;  // undone: back in line
    coming = false;
  }
  needDraw = true;
}

bool helpLed(uint32_t now, uint8_t& r, uint8_t& g, uint8_t& b) {
  if (!coming) return false;
  uint8_t level = 200;
  if (!calmMode()) {  // slow breathing, 3 s, never fully off
    uint32_t t = (now - comingAt) % 3000;
    uint32_t tri = t < 1500 ? t : 3000 - t;  // 0..1500..0
    level = 60 + tri * 160 / 1500;
  }
  r = g = b = level;
  return true;
}

const Screen helpScreen = {"HELP", enter, event, update};
