#include "master/help_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "master/help.h"
#include "master/roster.h"
#include "master/signin.h"

static uint8_t selected = 0;      // place in the queue
static uint16_t drawnChange = 0;  // helpChangeNo() when last drawn
static uint32_t drawnSecond = 0;  // wait times change every second
static bool needRedraw = true;
static uint8_t drawnRows = 0;
static uint8_t goingTo = 0;       // shown on the top line for a moment
static uint32_t goingUntil = 0;
static char drawnLine[32];

static constexpr int LIST_Y = BODY_Y + 34, ROW_H = 23;
static constexpr uint8_t ROWS = 6;

static void drawTopLine(uint32_t now) {
  char text[32];
  uint16_t colour = ST77XX_WHITE;
  if (goingTo && (int32_t)(goingUntil - now) > 0) {
    snprintf(text, sizeof(text), "On my way to %s", signinLabel(goingTo));
    colour = ST77XX_GREEN;
  } else if (helpLen() == 0) {
    snprintf(text, sizeof(text), "Nobody waiting");
    colour = COL_HINT;
  } else {
    snprintf(text, sizeof(text), "%u waiting for help", helpLen());
    colour = ST77XX_ORANGE;
  }
  char line[32];
  snprintf(line, sizeof(line), "%-26.26s", text);
  if (strcmp(line, drawnLine) == 0) return;
  strcpy(drawnLine, line);
  displayText(8, BODY_Y + 8, line, colour, 2);
}

static void drawList(uint32_t now) {
  uint8_t n = helpLen();
  uint8_t first = selected >= ROWS ? selected - ROWS + 1 : 0;  // keep the chosen one on screen
  uint8_t rows = 0;
  for (uint8_t r = 0; r < ROWS && first + r < n; r++, rows++) {
    uint8_t place = first + r;
    uint8_t id = helpIdAt(place);
    uint32_t s = helpWaitMs(place, now) / 1000;
    char buf[32];
    snprintf(buf, sizeof(buf), " %2u. %-10.10s  %2lu:%02lu ", place + 1, signinLabel(id),
             (unsigned long)(s / 60 % 100), (unsigned long)(s % 60));
    bool sel = place == selected;
    bool online = rosterInfo(id).state == RemoteState::ONLINE;
    uint16_t fg = sel ? ST77XX_BLACK : (online ? ST77XX_WHITE : COL_HINT);
    displayText(8, LIST_Y + r * ROW_H, buf, fg, 2, sel ? ST77XX_YELLOW : ST77XX_BLACK);
  }
  if (rows < drawnRows) {  // wipe rows that have gone (more than 6: turn to see them)
    lcd().fillRect(0, LIST_Y + rows * ROW_H, SCREEN_W, (ROWS - rows) * ROW_H, ST77XX_BLACK);
  }
  if (n == 0) {
    displayTextInBox(0, LIST_Y + 30, SCREEN_W, 30, "Students ask from", COL_HINT, 2);
    displayTextInBox(0, LIST_Y + 54, SCREEN_W, 30, "their menu: Help", COL_HINT, 2);
  }
  drawnRows = rows;
}

static void enter(uint32_t) {
  selected = 0;
  drawnLine[0] = '\0';
  needRedraw = true;
  displayFooter("1:send Arcade:going 3:undo");  // 1 = everyone to Help (main.cpp)
}

static void event(const InputEvent& ev, uint32_t now) {
  bool press = ev.type == EventType::ENC_CLICK ||
               (ev.type == EventType::BTN_PRESS && ev.button == BTN_ARCADE);
  if (ev.type == EventType::ENC_RIGHT && selected + 1 < helpLen()) {
    selected++;
  } else if (ev.type == EventType::ENC_LEFT && selected > 0) {
    selected--;
  } else if (press && helpLen()) {
    goingTo = helpIdAt(selected);
    goingUntil = now + 3000;
    helpServe(selected, now);
    selected = 0;  // back to the first in line
  } else if (ev.type == EventType::BTN_PRESS && ev.button == BTN_3) {
    if (helpUndo(now)) goingTo = 0;
  } else {
    return;
  }
  needRedraw = true;
}

static void update(uint32_t now) {
  if (selected >= helpLen()) selected = helpLen() ? helpLen() - 1 : 0;
  drawTopLine(now);
  uint32_t second = now / 1000;
  bool changed = helpChangeNo() != drawnChange;
  if (!needRedraw && !changed && second == drawnSecond) return;
  if (changed && !needRedraw) needRedraw = drawnRows == 0 || helpLen() == 0;  // empty text
  if (needRedraw) lcd().fillRect(0, LIST_Y, SCREEN_W, BODY_END - LIST_Y, ST77XX_BLACK);
  drawList(now);
  drawnChange = helpChangeNo();
  drawnSecond = second;
  needRedraw = false;
}

const Screen helpScreen = {"HELP", enter, event, update};
