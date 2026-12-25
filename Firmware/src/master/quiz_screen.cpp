#include "master/quiz_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "common/groups.h"
#include "common/quiz_sets.h"
#include "master/id_grid.h"
#include "master/quiz.h"
#include "master/roster.h"
#include "master/signin.h"

using proto::FALSE_START;
using proto::MAX_REMOTES;
using proto::NO_ANSWER;
using proto::NO_CORRECT;
using proto::QuizKind;

static uint8_t setChoice = DEFAULT_ANSWER_SET;
static uint8_t pickCorrect = 0;   // CLOSED: the answer the knob is on
static bool showGrid = false;     // REVEAL: grid instead of the chart

enum class Layout : uint8_t { NONE, SETUP, GRID, CHART, LIST, SECRET, NUMBER };
static Layout drawnLayout = Layout::NONE;
static bool needRedraw = true;    // the SETUP text or the chart
static char drawnLine[32];
static uint32_t drawnListHash = 0;

static constexpr int AREA_Y = BODY_Y + 30;  // below the top line
static constexpr int CHART_M = 10, CHART_GAP = 8;

// ---------- Drawing ----------

static bool isBuzz() {
  return quizKind() == QuizKind::BUZZ || quizKind() == QuizKind::BUZZ_GROUP ||
         quizKind() == QuizKind::PRIVATE || quizKind() == QuizKind::NUMBER;
}
static bool isNumber() { return quizKind() == QuizKind::NUMBER; }

// Number guess setup: how many digits (button 2), then the secret, one digit
// at a time (knob = digit, arcade = next digit, 3 = back)
static uint8_t numDigits = 3;
static bool enteringSecret = false;
static uint8_t secretDigits[4];
static uint8_t secretCursor = 0;
static uint32_t drawnNumberHash = 0;

// Elimination: how the next question is asked (knob), 1 twice ends the game
static uint8_t elimChoice = DEFAULT_ANSWER_SET;  // kept between questions and games (RAM only)
static uint32_t endArmedAt = 0;
static bool elimShown() {
  return (quizElimActive() || quizElimOver()) && quizKind() != QuizKind::CONFIDENCE &&
         quizKind() != QuizKind::POLL;
}
static const char* elimName(uint8_t how) {
  if (how == ELIM_FASTEST) return "Fastest";
  if (how == ELIM_RANDOM) return "Random";
  return answerSet(how).name;
}
static uint8_t elimWinner() {  // the one left, if just one
  if (quizElimLeft() != 1) return 0;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++)
    if (quizElimIn(id)) return id;
  return 0;
}

static uint16_t secretValue() {
  uint16_t v = 0;
  for (uint8_t i = 0; i < numDigits; i++) v = v * 10 + secretDigits[i];
  return v;
}
static bool isGroupChoice() { return quizKind() == QuizKind::CHOICE_GROUP; }

// SETUP: button 2 switches an answer set between Everyone and Groups
static bool groupMode = false;
static bool canUseGroups() {
  return rosterDealtGroups() > 0 && setChoice != TYPE_PRIVATE && setChoice != TYPE_NUMBER;
}

// Private: how the student is chosen (button 2 changes it)
enum PrivateMethod : uint8_t { PRIV_PRESS, PRIV_GRID, PRIV_WRONG, NUM_PRIV_METHODS };
static const char* const PRIV_NAMES[NUM_PRIV_METHODS] = {"First to press", "Pick on grid",
                                                         "Random wrong"};
static uint8_t privMethod = PRIV_PRESS;
static bool picking = false;  // Pick on grid: the knob is choosing an ID
static uint8_t pickId = 0;
static const char* notice = nullptr;  // short message on the top line
static uint32_t noticeUntil = 0;

// Answer timer choices (button 1 in SETUP)
static const uint8_t TIMER_CHOICES[] = {0, 10, 20, 30, 60};
static constexpr uint8_t NUM_TIMER_CHOICES = sizeof(TIMER_CHOICES);
static uint8_t timerChoice = 0;

static const char* timerName(uint8_t s) {
  static char buf[16];
  if (s == 0) return "Timer: off";
  if (s == 60) return "Timer: 1 min";
  snprintf(buf, sizeof(buf), "Timer: %u s", s);
  return buf;
}

static bool online(uint8_t id) { return rosterInfo(id).state == RemoteState::ONLINE; }

// Next online remote from `id` in direction dir (wraps); 0 if none online
static uint8_t nextOnline(uint8_t id, int dir) {
  for (int k = 0; k < MAX_REMOTES; k++) {
    id = (id + MAX_REMOTES + dir - 1) % MAX_REMOTES + 1;
    if (online(id)) return id;
  }
  return 0;
}

// "ID 5" or "RED", for fastest finger
static const char* whoName(uint8_t who, char* buf, size_t len) {
  if (quizKind() == QuizKind::BUZZ_GROUP) snprintf(buf, len, "%s", groupInfo(who).name);
  else snprintf(buf, len, "%s", signinLabel(who));  // the student's name, or "ID 5"
  return buf;
}

static void drawTopLine() {
  const AnswerSet& s = answerSet(quizAnswerSet());
  char text[40];
  char who[12];
  uint16_t colour = ST77XX_WHITE;
  switch (quizStage()) {
    case QuizStage::SETUP:
      if (notice && (int32_t)(millis() - noticeUntil) < 0) {
        snprintf(text, sizeof(text), "%s", notice);
        colour = ST77XX_ORANGE;
      } else if (picking) {
        snprintf(text, sizeof(text), "Who answers? %s", signinLabel(pickId));
        colour = ST77XX_YELLOW;
      } else if (enteringSecret) {
        snprintf(text, sizeof(text), "Set the secret number");
        colour = ST77XX_YELLOW;
      } else if (quizElimActive() && endArmedAt) {
        snprintf(text, sizeof(text), "1 again: end, all win");
        colour = ST77XX_ORANGE;
      } else if (quizElimActive()) {
        snprintf(text, sizeof(text), "Elimination: %u still in", quizElimLeft());
        colour = ST77XX_CYAN;
      } else {
        snprintf(text, sizeof(text), "Next: Q%u", quizShownNumber() + 1);
      }
      break;
    case QuizStage::ARMED:
      snprintf(text, sizeof(text), "Q%u Read it, then GO!", quizShownNumber());
      colour = ST77XX_CYAN;
      break;
    case QuizStage::GO:
      if (quizKind() == QuizKind::PRIVATE) {
        snprintf(text, sizeof(text), "Q%u Waiting for a press", quizShownNumber());
      } else {
        snprintf(text, sizeof(text), "Q%u GO!  %u pressed", quizShownNumber(), quizAnsweredCount());
      }
      colour = ST77XX_GREEN;
      break;
    case QuizStage::GUESSED:
      snprintf(text, sizeof(text), "Q%u %s: %u %s", quizShownNumber(), signinLabel(quizNumberLastWho()),
               quizNumberLastGuess(),
               quizNumberLastResult() == proto::GUESS_HIGHER ? "HIGHER" : "LOWER");
      colour = ST77XX_CYAN;
      break;
    case QuizStage::TURN:
      if (quizHasTurn() && isNumber()) {
        snprintf(text, sizeof(text), "Q%u %s is guessing", quizShownNumber(),
                 signinLabel(quizOrderWho(quizTurnIndex())));
        colour = ST77XX_YELLOW;
      } else if (quizHasTurn()) {
        snprintf(text, sizeof(text), "Q%u %s's turn", quizShownNumber(),
                 whoName(quizOrderWho(quizTurnIndex()), who, sizeof(who)));
        colour = ST77XX_YELLOW;
      } else {
        snprintf(text, sizeof(text), "Q%u Anyone else?", quizShownNumber());
      }
      break;
    case QuizStage::REVEAL:
      if (!isBuzz()) break;
      if (quizCorrect() == NO_CORRECT) {
        snprintf(text, sizeof(text), "Q%u Nobody got it", quizShownNumber());
      } else {
        snprintf(text, sizeof(text), "Q%u %s got it! +1", quizShownNumber(),
                 whoName(quizCorrect(), who, sizeof(who)));
        colour = ST77XX_GREEN;
      }
      break;
    case QuizStage::OPEN:
      if (isGroupChoice()) {
        snprintf(text, sizeof(text), "Q%u %s %u/%u groups", quizShownNumber(), s.name,
                 quizAnsweredCount(), rosterDealtGroups());
      } else {
        snprintf(text, sizeof(text), "Q%u %s  %u/%u in", quizShownNumber(), s.name,
                 quizAnsweredCount(), rosterOnlineCount());
      }
      break;
    case QuizStage::CLOSED:
      snprintf(text, sizeof(text), "Q%u Right answer? %s", quizShownNumber(), s.labels[pickCorrect]);
      colour = ST77XX_CYAN;
      break;
    default:
      break;
  }
  if (quizStage() == QuizStage::REVEAL && elimShown()) {
    // Elimination: who's out, or the winner
    uint8_t w = elimWinner();
    colour = ST77XX_GREEN;
    if (quizElimOver() && w) {
      snprintf(text, sizeof(text), "Winner: %s!  +1", signinLabel(w));
    } else if (quizElimOver()) {
      snprintf(text, sizeof(text), "Game over: %u win", quizElimLeft());
    } else if (quizElimNoneOut()) {
      snprintf(text, sizeof(text), "Q%u All wrong: none out", quizShownNumber());
      colour = ST77XX_ORANGE;
    } else if (isBuzz() && quizCorrect() != NO_CORRECT) {
      snprintf(text, sizeof(text), "Q%u %s still in!", quizShownNumber(), signinLabel(quizCorrect()));
    } else {
      snprintf(text, sizeof(text), "Q%u %u out, %u left", quizShownNumber(),
               quizElimOutThisQuestion(), quizElimLeft());
      colour = ST77XX_ORANGE;
    }
  } else if (quizStage() == QuizStage::REVEAL && !isBuzz()) {
      snprintf(text, sizeof(text), isGroupChoice() ? "Q%u %s: %u/%u groups" : "Q%u %s: %u/%u right",
               quizShownNumber(), s.labels[quizCorrect()], quizCountFor(quizCorrect()),
               quizAnsweredCount());
      colour = ST77XX_GREEN;
  }
  uint32_t left = quizTimeLeftMs(millis());
  if (left) {  // the answer timer is running: seconds left at the end of the line
    char secs[8];
    snprintf(secs, sizeof(secs), " %lus", (unsigned long)((left + 999) / 1000));
    size_t room = 26 - strlen(secs);
    if (strlen(text) > room) text[room] = '\0';
    strcat(text, secs);
    if (left <= 5000) colour = ST77XX_ORANGE;
  }
  char line[32];
  snprintf(line, sizeof(line), "%-26.26s", text);  // padded: wipes old text
  if (strcmp(line, drawnLine) == 0) return;
  strcpy(drawnLine, line);
  displayText(8, BODY_Y + 8, line, colour, 2);
}

// SETUP:   < A - D >        the question type
//          Everyone         2: who answers (or, for Private, how they're chosen)
//          Timer: 20 s      1: the answer timer
//          1: timer  2: groups
static void drawSetup() {
  lcd().fillRect(0, AREA_Y, SCREEN_W, BODY_END - AREA_Y, ST77XX_BLACK);
  char buf[24];
  snprintf(buf, sizeof(buf), "< %s >", quizTypeName(setChoice));
  uint8_t size = inkWidth(buf, 4) <= SCREEN_W - 8 ? 4 : 3;
  displayTextInBox(0, AREA_Y + 4, SCREEN_W, 40, buf, ST77XX_YELLOW, size);

  int y = AREA_Y + 50;
  const char* hint = "1: timer";
  if (quizElimActive()) {  // a game is on: how to ask the next question
    lcd().fillRect(0, AREA_Y, SCREEN_W, BODY_END - AREA_Y, ST77XX_BLACK);
    displayTextInBox(0, AREA_Y + 4, SCREEN_W, 30, "Elimination", ST77XX_CYAN, 3);
    snprintf(buf, sizeof(buf), "< %s >", elimName(elimChoice));
    displayTextInBox(0, AREA_Y + 44, SCREEN_W, 40, buf, ST77XX_YELLOW,
                     inkWidth(buf, 4) <= SCREEN_W - 8 ? 4 : 3);
    const char* how = elimChoice == ELIM_FASTEST ? "Ask aloud: fastest answers"
                      : elimChoice == ELIM_RANDOM ? "Someone who's not had a go"
                                                  : "Wrong or no answer = out";
    displayTextInBox(0, AREA_Y + 94, SCREEN_W, 20, how, ST77XX_WHITE, 2);
    displayTextInBox(0, AREA_Y + 122, SCREEN_W, 20, "1,1: end game, all win", COL_HINT, 2);
    return;
  }
  if (setChoice == TYPE_ELIM) {
    displayTextInBox(0, y, SCREEN_W, 28, "Everyone online is in", ST77XX_CYAN, 2);
    displayTextInBox(0, y + 30, SCREEN_W, 28, "Wrong = out. Last one wins", COL_HINT, 2);
    return;
  }
  if (setChoice == TYPE_NUMBER) {  // no timer: just how many digits
    snprintf(buf, sizeof(buf), "%u digit%s (0-%u)", numDigits, numDigits == 1 ? "" : "s",
             quizNumberMax(numDigits));
    displayTextInBox(0, y, SCREEN_W, 28, buf, ST77XX_CYAN, 3);
    displayTextInBox(0, y + 40, SCREEN_W, 20, "2: digits", COL_HINT, 2);
    return;
  }
  if (setChoice == TYPE_PRIVATE) {
    displayTextInBox(0, y, SCREEN_W, 28, PRIV_NAMES[privMethod], ST77XX_CYAN, 3);
    hint = "1: timer  2: how";
    y += 34;
  } else if (canUseGroups()) {
    displayTextInBox(0, y, SCREEN_W, 28, groupMode ? "Groups" : "Everyone",
                     groupMode ? ST77XX_CYAN : ST77XX_WHITE, 3);
    hint = "1: timer  2: groups";
    y += 34;
  }
  uint8_t t = TIMER_CHOICES[timerChoice];
  displayTextInBox(0, y, SCREEN_W, 28, timerName(t), t ? ST77XX_CYAN : COL_HINT, 3);
  displayTextInBox(0, y + 40, SCREEN_W, 20, hint, COL_HINT, 2);
}

// Number boxes, e.g. [3][8][4]; `cursor` boxed in white (-1 = none)
static void drawDigitBoxes(int y, const char* digits, uint8_t n, int cursor, uint16_t colour) {
  Adafruit_ST7789& tft = lcd();
  const int w = 56, gap = 12;
  int x0 = (SCREEN_W - n * w - (n - 1) * gap) / 2;
  for (uint8_t i = 0; i < n; i++) {
    int x = x0 + i * (w + gap);
    bool on = (int)i == cursor;
    tft.fillRoundRect(x, y, w, 70, 8, on ? colour : ST77XX_BLACK);
    for (int k = 0; k < 3; k++) tft.drawRoundRect(x + k, y + k, w - 2 * k, 70 - 2 * k, 8, colour);
    char d[2] = {digits[i], 0};
    displayTextInBox(x, y, w, 70, d, on ? ST77XX_BLACK : colour, 6);
  }
}

static void drawSecretEntry() {
  lcd().fillRect(0, AREA_Y, SCREEN_W, BODY_END - AREA_Y, ST77XX_BLACK);
  char d[5];
  for (uint8_t i = 0; i < numDigits; i++) d[i] = '0' + secretDigits[i];
  drawDigitBoxes(AREA_Y + 14, d, numDigits, secretCursor, ST77XX_YELLOW);
  displayTextInBox(0, AREA_Y + 96, SCREEN_W, 20, "Only shown here", COL_HINT, 2);
}

// Number guess in progress: the secret (only here), what's left, the last guess
static void drawNumber() {
  uint32_t hash = quizNumberLow() * 7 + quizNumberHigh() * 131 + quizNumberLastGuess() * 31 +
                  quizNumberLastWho() * 977 + (uint8_t)quizStage() * 13 + quizTurnIndex() +
                  quizOrderLen() * 3 + quizHasTurn();
  if (hash == drawnNumberHash && !needRedraw) return;
  drawnNumberHash = hash;
  lcd().fillRect(0, AREA_Y, SCREEN_W, BODY_END - AREA_Y, ST77XX_BLACK);
  char buf[32];
  snprintf(buf, sizeof(buf), "Secret: %u", quizNumberSecret());
  displayTextInBox(0, AREA_Y + 2, SCREEN_W, 30, buf, ST77XX_YELLOW, 3);
  snprintf(buf, sizeof(buf), "Between %u and %u", quizNumberLow(), quizNumberHigh());
  displayTextInBox(0, AREA_Y + 40, SCREEN_W, 26, buf, ST77XX_WHITE, 2);
  if (quizNumberLastWho()) {
    proto::GuessResult r = quizNumberLastResult();
    snprintf(buf, sizeof(buf), "%s: %u %s", signinLabel(quizNumberLastWho()), quizNumberLastGuess(),
             r == proto::GUESS_RIGHT ? "RIGHT!" : r == proto::GUESS_HIGHER ? "HIGHER" : "LOWER");
    uint16_t c = r == proto::GUESS_RIGHT ? ST77XX_GREEN
                 : r == proto::GUESS_HIGHER ? ST77XX_CYAN : ST77XX_ORANGE;
    displayTextInBox(0, AREA_Y + 74, SCREEN_W, 30, buf, c, inkWidth(buf, 3) <= SCREEN_W - 8 ? 3 : 2);
  }
  if (quizStage() == QuizStage::TURN || quizStage() == QuizStage::GO) {
    // Who's in line this round
    int n = 0;
    char line[40] = "";
    for (uint8_t i = quizTurnIndex() + (quizHasTurn() ? 1 : 0); i < quizOrderLen() && n < 4; i++, n++) {
      char one[20];
      snprintf(one, sizeof(one), "%s%s", n ? ", " : "Next: ", signinLabel(quizOrderWho(i)));
      if (strlen(line) + strlen(one) > 26) break;  // one line only
      strcat(line, one);
    }
    if (n == 0) snprintf(line, sizeof(line), "%u pressed", quizAnsweredCount());
    displayTextInBox(0, AREA_Y + 114, SCREEN_W, 22, line, COL_HINT, 2);
  }
}

static void drawChart() {
  Adafruit_ST7789& tft = lcd();
  tft.fillRect(0, AREA_Y, SCREEN_W, BODY_END - AREA_Y, ST77XX_BLACK);

  const AnswerSet& s = answerSet(quizAnswerSet());
  bool reveal = quizStage() == QuizStage::REVEAL;
  int n = s.count;
  int w = (SCREEN_W - 2 * CHART_M - (n - 1) * CHART_GAP) / n;
  int top = AREA_Y + 2, bottom = BODY_END - 4;
  int labelY = bottom - 30;          // letter row
  int barTop = top + 24, barBottom = labelY - 4;

  uint8_t most = 1;
  for (int i = 0; i < n; i++) most = max(most, quizCountFor(i));

  for (int i = 0; i < n; i++) {
    int x = CHART_M + i * (w + CHART_GAP);
    bool lit = reveal ? i == quizCorrect() : i == pickCorrect;
    uint16_t c = (reveal && !lit) ? COL_DARK_GREY : s.colours[i];

    uint8_t count = quizCountFor(i);
    int h = (barBottom - barTop) * count / most;
    tft.fillRect(x + 8, barBottom - h, w - 16, h, c);
    char num[4];
    snprintf(num, sizeof(num), "%u", count);
    displayTextInBox(x, barBottom - h - 20, w, 18, num, ST77XX_WHITE, 2);

    uint8_t size = 3;
    while (size > 1 && inkWidth(s.labels[i], size) > w - 6) size--;
    displayTextInBox(x, labelY, w, 30, s.labels[i], c, size);

    if (lit) {  // the chosen / right answer gets a box round it
      uint16_t edge = reveal ? ST77XX_GREEN : ST77XX_WHITE;
      tft.drawRoundRect(x, top, w, bottom - top, 6, edge);
      tft.drawRoundRect(x + 1, top + 1, w - 2, bottom - top - 2, 6, edge);
    }
  }
}

// Fastest finger: the presses, fastest first. The one answering is yellow,
// the ones marked wrong (or skipped) grey, the winner green.
static void drawList() {
  uint8_t n = quizOrderLen();
  uint32_t hash = n * 131 + quizTurnIndex() * 7 + (uint8_t)quizStage() + quizCorrect() * 977 + quizHasTurn();
  for (uint8_t i = 0; i < n; i++) hash = hash * 31 + quizOrderWho(i) * 7 + quizOrderMs(i);
  if (hash == drawnListHash && !needRedraw) return;
  drawnListHash = hash;

  lcd().fillRect(0, AREA_Y, SCREEN_W, BODY_END - AREA_Y, ST77XX_BLACK);
  if (n == 0) {
    displayTextInBox(0, AREA_Y + 40, SCREEN_W, 30, "Nobody pressed", COL_HINT, 2);
    return;
  }
  // Remotes: two columns of 7. Groups (8 at most, longer names): one column of 8.
  bool groups = quizKind() == QuizKind::BUZZ_GROUP;
  bool reveal = quizStage() == QuizStage::REVEAL;
  bool wide = groups || signinNamesInUse();  // longer names: one column of 8
  const int rows = wide ? 8 : 7, rowH = wide ? 18 : 20, colW = wide ? 304 : 160;
  const int nameX = groups ? 54 : wide ? 40 : 30;
  for (uint8_t i = 0; i < n && i < rows * (wide ? 1 : 2); i++) {
    int x = 8 + (i / rows) * colW, y = AREA_Y + 2 + (i % rows) * rowH;
    uint8_t who = quizOrderWho(i);
    uint16_t colour = ST77XX_WHITE;
    if (reveal && who == quizCorrect()) colour = ST77XX_GREEN;
    else if (i < quizTurnIndex()) colour = COL_DARK_GREY;          // wrong or skipped
    else if (!reveal && quizHasTurn() && i == quizTurnIndex()) colour = ST77XX_YELLOW;
    char buf[16];
    snprintf(buf, sizeof(buf), wide ? "%u." : "%u", i + 1);
    displayText(x, y, buf, COL_HINT, 2);
    if (groups) {
      const GroupInfo& g = groupInfo(who);
      lcd().fillRect(x + 36, y + 1, 12, 14, lcd().color565(g.r, g.g, g.b));
    }
    displayText(x + nameX, y, whoName(who, buf, sizeof(buf)), colour, 2);
    uint16_t ms = quizOrderMs(i);
    if (ms >= 10000) snprintf(buf, sizeof(buf), "10s+");  // keeps it clear of the name
    else snprintf(buf, sizeof(buf), "%u.%02us", ms / 1000, (ms % 1000) / 10);
    displayText(x + colW - 4 - textWidth(buf, 2), y, buf, colour, 2);
  }
}

static GridCell cellFor(uint8_t id) {
  RemoteInfo info = rosterInfo(id);
  if (quizStage() == QuizStage::SETUP && picking) {
    // Choosing who answers: yellow = chosen, dark red = got the last one wrong
    uint16_t fill = ST77XX_BLACK;
    if (info.state == RemoteState::ONLINE) {
      if (id == pickId) fill = ST77XX_YELLOW;
      else if (quizLastWrong(id)) fill = 0x6000;
    }
    return {info.state, fill};
  }
  uint16_t a = quizAnswerOf(id);
  uint16_t fill = ST77XX_BLACK;
  if (a == FALSE_START) {
    fill = ST77XX_ORANGE;  // pressed too early: out for this round
  } else if (a != NO_ANSWER && isGroupChoice() && quizStage() != QuizStage::REVEAL) {
    const GroupInfo& g = groupInfo(rosterGroupOf(id));  // its group has answered
    fill = lcd().color565(g.r, g.g, g.b);
  } else if (a != NO_ANSWER) {
    if (quizStage() == QuizStage::REVEAL) fill = a == quizCorrect() ? ST77XX_GREEN : 0xA000;  // red
    else fill = ST77XX_CYAN;
  }
  if (elimShown() && !quizElimIn(id) && a == NO_ANSWER) fill = COL_DARK_GREY;  // out
  if (info.state == RemoteState::NONE) fill = ST77XX_BLACK;
  return {info.state, fill};
}

static Layout wantedLayout() {
  switch (quizStage()) {
    case QuizStage::SETUP:
      if (enteringSecret) return Layout::SECRET;
      return picking ? Layout::GRID : Layout::SETUP;
    case QuizStage::OPEN:   return Layout::GRID;
    case QuizStage::CLOSED: return Layout::CHART;
    case QuizStage::ARMED:
    case QuizStage::GO:     return isNumber() && quizNumberLastWho() ? Layout::NUMBER : Layout::GRID;
    case QuizStage::TURN:   return isNumber() ? Layout::NUMBER : Layout::LIST;
    case QuizStage::GUESSED: return Layout::NUMBER;
    default:
      if (isNumber()) return Layout::NUMBER;
      if (isBuzz()) return Layout::LIST;
      return showGrid ? Layout::GRID : Layout::CHART;
  }
}

static void footer() {
  switch (quizStage()) {
    case QuizStage::SETUP:
      if (enteringSecret) {
        displayFooter(secretCursor + 1 < numDigits ? "Turn: digit Arcade: next"
                                                   : "Turn: digit Arcade: start");
      } else {
        displayFooter(picking ? "Turn: who  Arcade: ask" : "Turn: type  Arcade: ask");
      }
      break;
    case QuizStage::GUESSED: displayFooter("Arcade: next  1: show it"); break;
    case QuizStage::OPEN:   displayFooter("Arcade: close  3: undo"); break;
    case QuizStage::CLOSED: displayFooter("Turn: answer Arcade:reveal"); break;
    case QuizStage::REVEAL:
      displayFooter(isBuzz() ? "Arcade: next  3: undo" : "Arcade:next Turn:view");
      break;
    case QuizStage::ARMED: displayFooter("Arcade: GO!  3: undo"); break;
    case QuizStage::GO:    displayFooter("Arcade: end  3: undo"); break;
    case QuizStage::TURN:
      if (elimShown() && quizHasTurn()) displayFooter("1: in  2: out  3: undo");
      else if (isNumber()) displayFooter(quizHasTurn() ? "2: skip  3: undo" : "Arcade: end  3: undo");
      else displayFooter(quizHasTurn() ? "1:right 2:wrong 3:undo" : "Arcade: end  3: undo");
      break;
  }
}

static void changed() {  // after anything that changes the stage or a choice
  needRedraw = true;
  footer();
}

// ---------- Screen ----------

static void enter(uint32_t now) {
  quizLeaveCheck(now);  // a check isn't shown here: back to choosing a question
  enteringSecret = false;
  drawnLayout = Layout::NONE;
  drawnLine[0] = '\0';
  changed();
}

static void event(const InputEvent& ev, uint32_t now) {
  int turn = ev.type == EventType::ENC_RIGHT ? 1 : ev.type == EventType::ENC_LEFT ? -1 : 0;
  bool press = ev.type == EventType::ENC_CLICK ||
               (ev.type == EventType::BTN_PRESS && ev.button == BTN_ARCADE);

  if (picking && quizStage() == QuizStage::SETUP) {  // Pick on grid
    if (turn) pickId = nextOnline(pickId, turn);
    if (ev.type == EventType::BTN_PRESS && ev.button == BTN_3) picking = false;  // back
    if (press && pickId) {
      picking = false;
      quizStartWith(pickId, now);
    }
    changed();
    return;
  }

  if (enteringSecret && quizStage() == QuizStage::SETUP) {  // dialling the secret
    if (turn) secretDigits[secretCursor] = (secretDigits[secretCursor] + 10 + turn) % 10;
    if (ev.type == EventType::BTN_PRESS && ev.button == BTN_3) {
      if (secretCursor) secretCursor--;
      else enteringSecret = false;  // back
    }
    if (press) {
      if (secretCursor + 1 < numDigits) {
        secretCursor++;
      } else {
        enteringSecret = false;
        quizStartNumber(numDigits, secretValue(), now);
      }
    }
    changed();
    return;
  }

  if (ev.type == EventType::BTN_PRESS && ev.button == BTN_3) {
    if (quizUndo(now)) changed();
    return;
  }

  switch (quizStage()) {
    case QuizStage::SETUP:
      if (quizElimActive()) {  // a game is on
        if (turn) elimChoice = (elimChoice + NUM_ELIM_TYPES + turn) % NUM_ELIM_TYPES;
        if (ev.type == EventType::BTN_PRESS && ev.button == BTN_1) {
          if (endArmedAt && now - endArmedAt < 3000) {
            endArmedAt = 0;
            quizElimEnd(now);
            notice = "Game over: all still in win";
            noticeUntil = now + 3000;
          } else {
            endArmedAt = now ? now : 1;
          }
          changed();
          return;
        }
        if (press) {
          showGrid = false;
          if (!quizElimAsk(elimChoice, now)) {
            notice = "Nobody online to ask";
            noticeUntil = now + 2500;
          }
        }
        break;
      }
      if (press && setChoice == TYPE_ELIM) {
        quizElimStart(now);
        if (quizElimLeft() == 0) {
          notice = "No remotes online";
          noticeUntil = now + 2500;
        }
        // elimChoice is kept: a new game starts with the style used last
        changed();
        return;
      }
      if (turn) setChoice = (setChoice + NUM_QUIZ_TYPES + turn) % NUM_QUIZ_TYPES;
      if (ev.type == EventType::BTN_PRESS && ev.button == BTN_1) {
        timerChoice = (timerChoice + 1) % NUM_TIMER_CHOICES;
        quizSetTimer(TIMER_CHOICES[timerChoice]);
        changed();
        return;
      }
      if (ev.type == EventType::BTN_PRESS && ev.button == BTN_2 && setChoice == TYPE_NUMBER) {
        numDigits = numDigits % 4 + 1;
        changed();
        return;
      }
      if (press && setChoice == TYPE_NUMBER) {
        memset(secretDigits, 0, sizeof(secretDigits));
        secretCursor = 0;
        enteringSecret = true;
        changed();
        return;
      }
      if (ev.type == EventType::BTN_PRESS && ev.button == BTN_2) {
        if (setChoice == TYPE_PRIVATE) privMethod = (privMethod + 1) % NUM_PRIV_METHODS;
        else if (canUseGroups()) groupMode = !groupMode;
        changed();
        return;
      }
      if (press && setChoice == TYPE_PRIVATE) {
        showGrid = false;
        if (privMethod == PRIV_PRESS) {
          quizStart(TYPE_PRIVATE, false, now);
        } else if (privMethod == PRIV_GRID) {
          pickId = nextOnline(pickId ? pickId - 1 : 0, +1);
          if (pickId) picking = true;
          else notice = "No remotes online";
        } else {
          // Random from those who got the last multiple choice wrong (and are here)
          uint8_t ids[MAX_REMOTES], n = 0;
          for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
            if (online(id) && quizLastWrong(id)) ids[n++] = id;
          }
          if (n) quizStartWith(ids[random(0, n)], now);
          else notice = "Nobody got the last wrong";
        }
        if (notice) noticeUntil = now + 2500;
      } else if (press) {
        quizStart(setChoice, groupMode && canUseGroups(), now);
        showGrid = false;
      }
      break;
    case QuizStage::OPEN:
      if (press) {
        quizClose(now);
        pickCorrect = 0;
      }
      break;
    case QuizStage::CLOSED: {
      uint8_t n = answerSet(quizAnswerSet()).count;
      if (turn) pickCorrect = (pickCorrect + n + turn) % n;
      if (press) {
        quizReveal(pickCorrect, now);
        showGrid = false;
      }
      break;
    }
    case QuizStage::REVEAL:
      if (turn && !isBuzz()) showGrid = !showGrid;
      if (press) quizNext(now);
      break;
    case QuizStage::ARMED:
      if (press) quizGo(now);
      break;
    case QuizStage::GO:
      if (press) quizEndRound(now);
      break;
    case QuizStage::GUESSED:
      if (press) quizNextGuess(now);
      if (ev.type == EventType::BTN_PRESS && ev.button == BTN_1) {
        quizEndRound(now);  // show everyone the number: nobody got it
        press = true;
      }
      break;
    case QuizStage::TURN:
      if (press && !(isNumber() && quizHasTurn())) quizEndRound(now);
      if (ev.type == EventType::BTN_PRESS && ev.button == BTN_1 && !isNumber()) {
        quizRight(now);
        press = true;
      }
      if (ev.type == EventType::BTN_PRESS && ev.button == BTN_2) {
        quizWrong(now);
        press = true;
      }
      break;
  }
  if (turn || press) changed();
}

static void update(uint32_t now) {
  if (notice && (int32_t)(now - noticeUntil) >= 0) notice = nullptr;
  if (endArmedAt && now - endArmedAt >= 3000) {
    endArmedAt = 0;
    drawnLine[0] = '\0';
  }
  Layout want = wantedLayout();
  if (want != drawnLayout) {
    lcd().fillRect(0, AREA_Y, SCREEN_W, BODY_END - AREA_Y, ST77XX_BLACK);
    if (want == Layout::GRID) gridReset();
    drawnLayout = want;
    needRedraw = true;
  }
  drawTopLine();
  static bool drawnHasTurn = false;  // the footer changes when a turn starts or ends
  if (quizHasTurn() != drawnHasTurn) {
    drawnHasTurn = quizHasTurn();
    footer();
  }
  if (want == Layout::GRID) {
    gridUpdate(cellFor);  // only redraws boxes that changed
  } else if (want == Layout::LIST) {
    drawList();  // only redraws when the presses or turn change
  } else if (want == Layout::NUMBER) {
    drawNumber();  // only redraws when something changes
  } else if (needRedraw) {
    if (want == Layout::SETUP) drawSetup();
    else if (want == Layout::SECRET) drawSecretEntry();
    else drawChart();
  }
  needRedraw = false;
}

const Screen quizScreen = {"QUIZ", enter, event, update};
