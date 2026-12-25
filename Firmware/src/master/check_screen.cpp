#include "master/check_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "common/quiz_sets.h"
#include "master/id_grid.h"
#include "master/lights.h"
#include "master/quiz.h"
#include "master/roster.h"

using proto::NO_ANSWER;
using proto::QuizKind;

enum CheckType : uint8_t { CHECK_CONFIDENCE, CHECK_POLL, CHECK_TRAFFIC, NUM_CHECK_TYPES };
static const char* const CHECK_NAMES[NUM_CHECK_TYPES] = {"< Confidence >", "< Poll >",
                                                         "< Traffic light >"};

// Traffic light: live counts, no asking/closing. 3 twice (within 3 s) clears.
static const char* const LIGHT_WORDS[4] = {"", "Stuck", "Not sure", "All good"};
static const uint16_t LIGHT_COLOURS[4] = {COL_HINT, ST77XX_RED, ST77XX_ORANGE, ST77XX_GREEN};
static uint16_t drawnLightsNo = 0;
static uint32_t clearArmedAt = 0;  // first 3 press (0 = none)
static constexpr uint32_t CLEAR_WINDOW_MS = 3000;
static uint8_t checkType = CHECK_CONFIDENCE;
static uint8_t pollSet = DEFAULT_ANSWER_SET;

enum class View : uint8_t { NONE, IDLE, GRID, CHART };
static View drawnView = View::NONE;
static bool needRedraw = true;
static char drawnLine[32];

static constexpr int AREA_Y = BODY_Y + 30;

static bool isPoll() { return quizKind() == QuizKind::POLL; }

static bool active() {
  bool check = quizKind() == QuizKind::CONFIDENCE || isPoll();
  return check && (quizStage() == QuizStage::OPEN || quizStage() == QuizStage::CLOSED);
}

static View wantedView() {
  if (!active()) return View::IDLE;
  return quizStage() == QuizStage::OPEN ? View::GRID : View::CHART;
}

// The class average, e.g. 34 = 3.4 (0 = nobody answered)
static int averageTimes10() {
  int n = 0, sum = 0;
  for (uint8_t i = 0; i < 5; i++) {
    n += quizCountFor(i);
    sum += quizCountFor(i) * (i + 1);
  }
  return n ? (sum * 10 + n / 2) / n : 0;
}

static void drawTopLine() {
  char text[32];
  uint16_t colour = ST77XX_WHITE;
  if (!active() && checkType == CHECK_TRAFFIC) {
    if (clearArmedAt) {
      snprintf(text, sizeof(text), "Press 3 again to clear");
      colour = ST77XX_ORANGE;
    } else {
      snprintf(text, sizeof(text), "Live: %u not set", lightsCount(proto::LIGHT_NONE));
      colour = ST77XX_CYAN;
    }
  } else if (!active()) {
    snprintf(text, sizeof(text), "Not scored, anonymous");
    colour = COL_HINT;
  } else if (quizStage() == QuizStage::OPEN) {
    snprintf(text, sizeof(text), "%s  %u/%u in", isPoll() ? "Vote!" : "How sure?",
             quizAnsweredCount(), rosterOnlineCount());
    colour = ST77XX_CYAN;
  } else if (isPoll()) {
    snprintf(text, sizeof(text), "Poll: %u votes", quizAnsweredCount());
    colour = ST77XX_GREEN;
  } else {
    int avg = averageTimes10();
    snprintf(text, sizeof(text), "Average %d.%d  (%u in)", avg / 10, avg % 10, quizAnsweredCount());
    colour = ST77XX_GREEN;
  }
  char line[32];
  snprintf(line, sizeof(line), "%-26.26s", text);
  if (strcmp(line, drawnLine) == 0) return;
  strcpy(drawnLine, line);
  displayText(8, BODY_Y + 8, line, colour, 2);
}

static void drawIdle() {
  lcd().fillRect(0, AREA_Y, SCREEN_W, BODY_END - AREA_Y, ST77XX_BLACK);
  const char* name = CHECK_NAMES[checkType];
  displayTextInBox(0, AREA_Y + 2, SCREEN_W, 36, name, ST77XX_YELLOW,
                   inkWidth(name, 3) <= SCREEN_W - 8 ? 3 : 2);
  if (checkType == CHECK_TRAFFIC) {
    for (uint8_t c = proto::LIGHT_RED; c <= proto::LIGHT_GREEN; c++) {
      int y = AREA_Y + 44 + (c - 1) * 34;
      lcd().fillCircle(60, y + 14, 13, LIGHT_COLOURS[c]);
      displayText(86, y + 4, LIGHT_WORDS[c], LIGHT_COLOURS[c], 3);
      char num[6];
      snprintf(num, sizeof(num), "%u", lightsCount((proto::Light)c));
      displayText(SCREEN_W - 30 - textWidth(num, 3), y + 4, num, ST77XX_WHITE, 3);
    }
    drawnLightsNo = lightsChangeNo();
  } else if (checkType == CHECK_CONFIDENCE) {
    for (uint8_t i = 0; i < 5; i++) {  // the scale, in its colours
      char buf[24];
      snprintf(buf, sizeof(buf), "%u  %s", i + 1, CONFIDENCE_WORDS[i]);
      displayText(70, AREA_Y + 44 + i * 20, buf, CONFIDENCE.colours[i], 2);
    }
  } else {
    displayTextInBox(0, AREA_Y + 54, SCREEN_W, 30, answerSet(pollSet).name, ST77XX_CYAN, 3);
    displayTextInBox(0, AREA_Y + 100, SCREEN_W, 20, "2: answers", COL_HINT, 2);
  }
}

static void drawChart() {
  Adafruit_ST7789& tft = lcd();
  tft.fillRect(0, AREA_Y, SCREEN_W, BODY_END - AREA_Y, ST77XX_BLACK);
  const AnswerSet& s = answerSet(quizAnswerSet());
  const int m = 10, gap = 8, n = s.count;
  int w = (SCREEN_W - 2 * m - (n - 1) * gap) / n;
  int labelY = BODY_END - 30, barTop = AREA_Y + 24, barBottom = labelY - 4;
  uint8_t most = 1;
  for (int i = 0; i < n; i++) most = max(most, quizCountFor(i));
  for (int i = 0; i < n; i++) {
    int x = m + i * (w + gap);
    uint8_t count = quizCountFor(i);
    int h = (barBottom - barTop) * count / most;
    tft.fillRect(x + 8, barBottom - h, w - 16, h, s.colours[i]);
    char num[4];
    snprintf(num, sizeof(num), "%u", count);
    displayTextInBox(x, barBottom - h - 20, w, 18, num, ST77XX_WHITE, 2);
    uint8_t size = 3;
    while (size > 1 && inkWidth(s.labels[i], size) > w - 6) size--;
    displayTextInBox(x, labelY, w, 30, s.labels[i], s.colours[i], size);
  }
}

// Anonymous: the grid only shows who has answered, never what
static GridCell cellFor(uint8_t id) {
  RemoteInfo info = rosterInfo(id);
  bool in = info.state != RemoteState::NONE && quizAnswerOf(id) != NO_ANSWER;
  return {info.state, in ? (uint16_t)ST77XX_CYAN : (uint16_t)ST77XX_BLACK};
}

static void footer() {
  switch (wantedView()) {
    case View::GRID:  displayFooter("Arcade: close  3: undo"); break;
    case View::CHART: displayFooter("Arcade: done  3: undo"); break;
    default:
      displayFooter(checkType == CHECK_TRAFFIC ? "Arcade: send  3,3: clear"
                                               : "Arcade: ask  Hold: menu");
      break;
  }
}

static void ask(uint32_t now) {
  if (checkType == CHECK_POLL) quizStartPoll(pollSet, now);
  else quizStartCheck(now);
}

static void enter(uint32_t now) {
  quizLeaveCheck(now);  // always start at choosing
  drawnView = View::NONE;
  drawnLine[0] = '\0';
  needRedraw = true;
}

static void event(const InputEvent& ev, uint32_t now) {
  bool press = ev.type == EventType::ENC_CLICK ||
               (ev.type == EventType::BTN_PRESS && ev.button == BTN_ARCADE);
  int turn = ev.type == EventType::ENC_RIGHT ? 1 : ev.type == EventType::ENC_LEFT ? -1 : 0;

  bool traffic = !active() && checkType == CHECK_TRAFFIC;
  if (traffic && ev.type == EventType::BTN_PRESS && ev.button == BTN_3) {
    if (clearArmedAt && now - clearArmedAt < CLEAR_WINDOW_MS) {
      lightsClear();
      clearArmedAt = 0;
    } else {
      clearArmedAt = now ? now : 1;
    }
  } else if (traffic && press) {
    rosterSendScreen(proto::ScreenId::TRAFFIC, 0, now);  // everyone to the traffic light
  } else if (ev.type == EventType::BTN_PRESS && ev.button == BTN_3 && active()) {
    quizUndo(now);
  } else if (press) {
    if (!active()) ask(now);
    else if (quizStage() == QuizStage::OPEN) quizClose(now);
    else quizLeaveCheck(now);  // results: done (they stay on the remotes)
  } else if (!active() && turn) {
    checkType = (checkType + NUM_CHECK_TYPES + turn) % NUM_CHECK_TYPES;
    clearArmedAt = 0;
    footer();
  } else if (!active() && checkType == CHECK_POLL && ev.type == EventType::BTN_PRESS &&
             ev.button == BTN_2) {
    pollSet = (pollSet + 1) % NUM_ANSWER_SETS;
  } else {
    return;
  }
  needRedraw = true;
}

static void update(uint32_t now) {
  View want = wantedView();
  if (clearArmedAt && now - clearArmedAt >= CLEAR_WINDOW_MS) clearArmedAt = 0;
  // Traffic light counts are live: redraw when one changes
  static uint8_t drawnOnline = 0;
  if (want == View::IDLE && checkType == CHECK_TRAFFIC &&
      (lightsChangeNo() != drawnLightsNo || rosterOnlineCount() != drawnOnline)) {
    drawnOnline = rosterOnlineCount();  // a remote going offline drops out of the counts
    needRedraw = true;
  }
  if (want != drawnView) {
    if (want == View::GRID) {
      lcd().fillRect(0, AREA_Y, SCREEN_W, BODY_END - AREA_Y, ST77XX_BLACK);
      gridReset();
    }
    drawnView = want;
    needRedraw = true;
    footer();
  }
  drawTopLine();
  if (want == View::GRID) gridUpdate(cellFor);
  else if (needRedraw) want == View::CHART ? drawChart() : drawIdle();
  needRedraw = false;
}

const Screen checkScreen = {"CHECK", enter, event, update};
