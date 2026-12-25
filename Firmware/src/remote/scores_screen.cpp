#include "remote/scores_screen.h"

#include <Arduino.h>

#include "remote/name_screen.h"
#include "common/display.h"
#include "common/groups.h"
#include "remote/class_state.h"
#include "remote/link.h"

using namespace proto;

static uint16_t remoteScore[MAX_REMOTES + 1];
static uint16_t groupScore[MAX_GROUPS + 1];
static bool groupView = false;
static int forcedView = -1;  // -1: choose by group; 0/1 from the master
static bool needDraw = true;

// Podium: 2nd on the left, 1st in the middle (tallest), 3rd on the right.
static constexpr int BLOCK_W = 96, BLOCK_BOTTOM = 182;
static const int BLOCK_X[3] = {112, 10, 214};  // place 1, 2, 3
static const int BLOCK_H[3] = {96, 72, 54};
static const uint16_t MEDAL[3] = {0xFEA0, 0xC618, 0xCB00};  // gold, silver, bronze

struct Entry {
  uint8_t who;
  uint16_t points;
};

uint16_t myScore() {
  uint8_t id = linkId();
  return (id >= 1 && id <= MAX_REMOTES) ? remoteScore[id] : 0;
}

uint16_t myGroupScore() {
  uint8_t g = classState.group;
  return (g >= 1 && g <= MAX_GROUPS) ? groupScore[g] : 0;
}

void scoresReceive(const ScoresMsg& m) {
  if (m.scoresNo == classState.scoresNo) return;  // a resend we have
  classState.scoresNo = m.scoresNo;
  memcpy(remoteScore, m.remote, sizeof(remoteScore));
  memcpy(groupScore, m.group, sizeof(groupScore));
  needDraw = true;
}

void scoresShowGroups(bool groups) { forcedView = groups; }

// Top 3 with points (highest first, equal points in number order)
static uint8_t top3(Entry* out) {
  uint8_t n = 0;
  uint8_t last = groupView ? MAX_GROUPS : MAX_REMOTES;
  for (int k = 0; k < 3; k++) {
    Entry best = {0, 0};
    for (uint8_t i = 1; i <= last; i++) {
      uint16_t p = groupView ? groupScore[i] : remoteScore[i];
      bool taken = false;
      for (uint8_t j = 0; j < n; j++) taken |= out[j].who == i;
      if (!taken && p > best.points) best = {i, p};
    }
    if (best.who == 0) break;
    out[n++] = best;
  }
  return n;
}

static void drawBlock(uint8_t place, uint8_t slot, const Entry& e) {
  Adafruit_ST7789& tft = lcd();
  int x = BLOCK_X[slot], h = BLOCK_H[slot], y = BLOCK_BOTTOM - h;
  uint16_t fill = MEDAL[place - 1];
  char name[12];
  uint16_t nameColour = ST77XX_WHITE;
  if (groupView) {
    const GroupInfo& g = groupInfo(e.who);
    fill = tft.color565(g.r, g.g, g.b);  // the group's own colour
    snprintf(name, sizeof(name), "%s", g.name);
    nameColour = fill == ST77XX_BLACK ? ST77XX_WHITE : fill;
  } else {
    snprintf(name, sizeof(name), "%s", remoteLabel(e.who));  // the student's name, or "ID 3"
  }
  tft.fillRoundRect(x, y, BLOCK_W, h, 6, fill);
  uint8_t size = 3;
  while (size > 1 && inkWidth(name, size) > BLOCK_W) size--;
  displayTextInBox(x, y - 30, BLOCK_W, 26, name, nameColour, size);

  int r = (fill >> 11) << 3, g = ((fill >> 5) & 0x3F) << 2, b = (fill & 0x1F) << 3;
  uint16_t ink = (r * 3 + g * 6 + b) / 10 > 100 ? ST77XX_BLACK : ST77XX_WHITE;
  char buf[8];
  snprintf(buf, sizeof(buf), "%u", place);
  displayTextInBox(x, y + 4, BLOCK_W, 34, buf, ink, 4);
  snprintf(buf, sizeof(buf), "%u pt%s", e.points, e.points == 1 ? "" : "s");
  if (h >= 60) displayTextInBox(x, BLOCK_BOTTOM - 22, BLOCK_W, 18, buf, ink, 2);
  else displayTextInBox(x, y + 38, BLOCK_W, 16, buf, ink, 2);
}

static void draw() {
  needDraw = false;
  lcd().fillRect(0, BODY_Y, SCREEN_W, BODY_END - BODY_Y, ST77XX_BLACK);

  Entry top[3];
  uint8_t n = top3(top);
  if (n == 0) {
    displayTextInBox(0, BODY_Y + 50, SCREEN_W, 40, "No points yet", ST77XX_WHITE, 3);
  }
  uint8_t place = 1;
  for (uint8_t i = 0; i < n; i++) {
    if (i > 0 && top[i].points < top[i - 1].points) place = i + 1;  // equal points share a place
    drawBlock(place, i, top[i]);
  }

  char mine[28];
  if (groupView && classState.group) {
    uint16_t p = groupScore[classState.group];
    snprintf(mine, sizeof(mine), "Your group: %u point%s", p, p == 1 ? "" : "s");
  } else {
    snprintf(mine, sizeof(mine), "You: %u point%s", myScore(), myScore() == 1 ? "" : "s");
  }
  displayTextInBox(0, BLOCK_BOTTOM + 6, SCREEN_W, 22, mine, ST77XX_CYAN, 2);
}

static void enter(uint32_t) {
  groupView = forcedView >= 0 ? forcedView == 1 : classState.group != 0;
  forcedView = -1;
  displayFooter("Hold: menu");
  draw();
}

static void update(uint32_t) {
  if (needDraw) draw();
}

const Screen scoresScreen = {"SCORES", enter, nullptr, update};
