#include "master/scores_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "common/groups.h"
#include "master/quiz.h"
#include "master/roster.h"
#include "master/signin.h"
#include "master/scores.h"

using proto::MAX_GROUPS;
using proto::MAX_REMOTES;

static constexpr uint32_t CONFIRM_MS = 3000;  // second press of 3 must come within this
static constexpr int ROWS = 7, COLS = 2;      // 14 places on screen
static constexpr int LIST_Y = BODY_Y + 32, ROW_H = 25, COL_W = 160;

static bool groupView = false;
static uint32_t resetAskedAt = 0;
static bool resetAsked = false;
static uint16_t drawnHash = 0xFFFF;  // what's on screen, to redraw only on change
static char drawnLine[32];

struct Entry {
  uint8_t who;  // remote ID or group number
  uint16_t points;
};

// Highest first; equal points in ID order. Returns how many.
static uint8_t ranked(Entry* out) {
  uint8_t n = 0;
  if (groupView) {
    for (uint8_t g = 1; g <= rosterDealtGroups(); g++) out[n++] = {g, groupScoreOf(g)};
  } else {
    for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
      if (rosterInfo(id).state != RemoteState::NONE) out[n++] = {id, scoreOf(id)};
    }
  }
  for (uint8_t i = 1; i < n; i++) {  // insertion sort: small lists
    Entry e = out[i];
    int j = i - 1;
    while (j >= 0 && out[j].points < e.points) {
      out[j + 1] = out[j];
      j--;
    }
    out[j + 1] = e;
  }
  return n;
}

static void drawTopLine(uint32_t now) {
  char text[32];
  uint16_t colour = ST77XX_WHITE;
  if (resetAsked) {
    snprintf(text, sizeof(text), "Press 3 again: new quiz!");
    colour = ST77XX_ORANGE;
  } else {
    snprintf(text, sizeof(text), "%s  3,3: new quiz", groupView ? "< Groups >" : "< Remotes >");
  }
  char line[32];
  snprintf(line, sizeof(line), "%-26.26s", text);
  if (strcmp(line, drawnLine) == 0) return;
  strcpy(drawnLine, line);
  displayText(8, BODY_Y + 8, line, colour, 2);
}

static void drawList() {
  Entry list[MAX_REMOTES];
  uint8_t n = ranked(list);

  // Only redraw when something changed
  uint16_t hash = n * 31 + groupView;
  for (uint8_t i = 0; i < n; i++) hash = hash * 31 + list[i].who * 7 + list[i].points;
  if (hash == drawnHash) return;
  drawnHash = hash;

  lcd().fillRect(0, LIST_Y, SCREEN_W, BODY_END - LIST_Y, ST77XX_BLACK);
  if (n == 0) {
    displayTextInBox(0, LIST_Y + 40, SCREEN_W, 30,
                     groupView ? "No groups dealt" : "No remotes yet", COL_HINT, 2);
    return;
  }
  // Names are longer than "ID 7": then one column of 8 places
  bool wide = !groupView && signinNamesInUse();
  int rows = wide ? 8 : ROWS, cols = wide ? 1 : COLS, rowH = wide ? 18 : ROW_H;
  int colW = wide ? SCREEN_W - 16 : COL_W;
  uint8_t place = 1;
  for (uint8_t i = 0; i < n && i < rows * cols; i++) {
    if (i > 0 && list[i].points < list[i - 1].points) place = i + 1;  // equal points share a place
    int x = 8 + (i / rows) * colW, y = LIST_Y + (i % rows) * rowH;
    char name[16];
    uint16_t colour = i < 3 && list[i].points ? ST77XX_YELLOW : ST77XX_WHITE;
    if (groupView) {
      const GroupInfo& g = groupInfo(list[i].who);
      lcd().fillRect(x + 36, y + 1, 12, 14, lcd().color565(g.r, g.g, g.b));
      snprintf(name, sizeof(name), "%s", g.name);
    } else {
      snprintf(name, sizeof(name), "%s", signinLabel(list[i].who));
    }
    char buf[8];
    snprintf(buf, sizeof(buf), "%u.", place);
    displayText(x, y, buf, COL_HINT, 2);
    displayText(x + (groupView ? 54 : 36), y, name, colour, 2);
    snprintf(buf, sizeof(buf), "%u", list[i].points);
    displayText(x + colW - 4 - textWidth(buf, 2), y, buf, colour, 2);
  }
}

static void enter(uint32_t) {
  if (rosterDealtGroups() == 0) groupView = false;
  drawnHash = 0xFFFF;
  drawnLine[0] = '\0';
  resetAsked = false;
  displayFooter("Arcade: show  Turn: view");
}

static void event(const InputEvent& ev, uint32_t now) {
  switch (ev.type) {
    case EventType::ENC_LEFT:
    case EventType::ENC_RIGHT:
      groupView = !groupView && rosterDealtGroups() > 0;
      break;
    case EventType::ENC_CLICK:
      rosterSendScreen(proto::ScreenId::SCORES, groupView, now);
      break;
    case EventType::BTN_PRESS:
      if (ev.button == BTN_ARCADE) {
        rosterSendScreen(proto::ScreenId::SCORES, groupView, now);
      } else if (ev.button == BTN_3) {
        if (resetAsked && now - resetAskedAt < CONFIRM_MS) {
          scoresReset();
          quizNewSeries(now);
          resetAsked = false;
        } else {
          resetAsked = true;
          resetAskedAt = now;
        }
      }
      break;
    default:
      break;
  }
}

static void update(uint32_t now) {
  if (resetAsked && now - resetAskedAt >= CONFIRM_MS) resetAsked = false;
  drawTopLine(now);
  drawList();
}

const Screen scoresScreen = {"SCORES", enter, event, update};
