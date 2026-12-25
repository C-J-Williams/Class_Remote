#include "remote/quiz_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "common/groups.h"
#include "common/quiz_sets.h"
#include "remote/class_state.h"
#include "remote/link.h"
#include "remote/name_screen.h"
#include "remote/scores_screen.h"

using namespace proto;

static constexpr uint32_t RESEND_MS = 400;  // answer not confirmed yet: send again

static QuizPhase phase = QuizPhase::NONE;
static uint8_t set = DEFAULT_ANSWER_SET;
static uint8_t correct = NO_CORRECT;
static uint8_t selected = 0;  // where the knob is
static bool acked = false;    // the master has our answer
static bool tooLate = false;  // we locked in after answers closed
static uint32_t sentAt = 0;
static bool needDraw = true;
static int drawnScore = -1;  // points shown on the reveal (-1 = none shown)

// Fastest finger
static QuizKind kind = QuizKind::CHOICE;
static uint32_t goAt = 0;     // when GO was (our clock), if goKnown
static bool goKnown = false;
static uint8_t turnIndex = 0;
static uint8_t orderLen = 0;
static uint8_t order[BUZZ_ORDER];

static const int BODY_H = BODY_END - BODY_Y;
static constexpr int BOX_M = 10, BOX_GAP = 8;
static constexpr int BOX_Y = BODY_Y + 22, BOX_H = 96;  // room above for the timer bar
static constexpr int MSG_Y = BOX_Y + BOX_H + 8, MSG_H = BODY_END - MSG_Y;

// Answer timer: a bar along the top of the body that shrinks smoothly, and
// the seconds left at its right. Orange for the last 5 s. No flashing.
static uint32_t timerEndsAt = 0;
static uint32_t timerTotalMs = 0;  // 0 = no timer on this step
static int drawnBarW = -1;
static int drawnSecs = -1;
static uint16_t drawnBarColour = 0;
static bool timeUpShown = false;
static constexpr int TIMER_Y = BODY_Y + 2, TIMER_H = 14, BAR_X = 4, BAR_W = 268;

static bool answered() { return classState.answer != NO_ANSWER; }
static bool timerShown() { return timerTotalMs && phase == QuizPhase::OPEN; }
static bool timeUp(uint32_t now) {
  return timerShown() && (int32_t)(now - timerEndsAt) >= 0;
}
static bool isBuzz() {
  return kind == QuizKind::BUZZ || kind == QuizKind::BUZZ_GROUP || kind == QuizKind::PRIVATE ||
         kind == QuizKind::NUMBER;
}
static bool isNumber() { return kind == QuizKind::NUMBER; }

// Number guess (from the master's QUESTION)
static uint8_t numDigits = 3;
static uint8_t guessSeq = 0;
static uint16_t numLow = 0, numHigh = 999, lastGuess = 0, numSecret = 0;
static uint8_t lastWho = 0, lastResult = GUESS_NONE;
// Our guess while it's our turn: one digit at a time
static uint8_t guessDigits[4];
static uint8_t guessCursor = 0;
static bool guessSent = false;
static uint16_t guessValue = 0;
static uint32_t guessSentAt = 0;

// Elimination game
static uint8_t elim = ELIM_NONE;
static uint8_t inMask[(MAX_REMOTES + 8) / 8];
static uint8_t elimLeft = 0;
static bool noneOut = false;
static bool amIn() { return maskHas(inMask, linkId()); }
static bool amOut() { return elim == ELIM_ON && !amIn(); }
static bool isPrivate() { return kind == QuizKind::PRIVATE; }
static bool isConfidence() { return kind == QuizKind::CONFIDENCE; }
static bool isPoll() { return kind == QuizKind::POLL; }
static bool isCheck() { return isConfidence() || isPoll(); }  // not scored, anonymous
static uint8_t tally[5];  // CLOSED: the class's answers (the check's results)
static bool isGroupChoice() { return kind == QuizKind::CHOICE_GROUP; }
static bool noGroup() { return (isGroupChoice() || kind == QuizKind::BUZZ_GROUP) && classState.group == 0; }
static bool falseStart() { return classState.answer == FALSE_START; }
static bool pressed() { return answered() && !falseStart(); }

// Is `who` (a remote ID, or a group in fastest group) us?
static bool isMe(uint8_t who) {
  if (kind == QuizKind::BUZZ_GROUP) return classState.group != 0 && who == classState.group;
  return who == linkId();
}

static int myPlace() {  // where we are in the presses (-1 = not listed)
  for (uint8_t i = 0; i < orderLen; i++) {
    if (isMe(order[i])) return i;
  }
  return -1;
}

static bool hasTurn() { return phase == QuizPhase::TURN && turnIndex < orderLen; }

// We (or our group) had a turn and were marked wrong, or skipped: done for this question
static bool hadTurn() {
  int place = myPlace();
  return place >= 0 && place < turnIndex;
}

static bool canPress() {
  bool open = phase == QuizPhase::ARMED || phase == QuizPhase::OPEN || phase == QuizPhase::TURN;
  if (isPrivate() && hasTurn()) open = false;  // someone is answering alone
  if (timeUp(millis())) open = false;           // the timer has run out
  if (hadTurn()) open = false;                  // one go per question (or per group)
  if (amOut()) open = false;                    // out of the elimination game
  return isBuzz() && open && !answered() && (kind != QuizKind::BUZZ_GROUP || classState.group != 0);
}

// Did we (or our group) win this one? Decides the reveal's colours.
static bool revealIsWin() {
  if (isBuzz()) return correct != NO_CORRECT && isMe(correct);
  return answered() && classState.answer == correct;
}

static const char* whoName(uint8_t who, char* buf, size_t len) {
  if (kind == QuizKind::BUZZ_GROUP) snprintf(buf, len, "%s", groupInfo(who).name);
  else snprintf(buf, len, "%s", remoteLabel(who));  // the student's name, or "ID 5"
  return buf;
}

static uint16_t whoColour(uint8_t who) {
  if (kind != QuizKind::BUZZ_GROUP) return ST77XX_WHITE;
  const GroupInfo& g = groupInfo(who);
  uint16_t c = lcd().color565(g.r, g.g, g.b);
  return c == ST77XX_BLACK ? ST77XX_WHITE : c;
}

static const char* ordinal(uint8_t n) {  // 2 -> "2nd"
  static char buf[8];
  const char* suffix = "th";
  if (n % 100 < 11 || n % 100 > 13) {
    if (n % 10 == 1) suffix = "st";
    else if (n % 10 == 2) suffix = "nd";
    else if (n % 10 == 3) suffix = "rd";
  }
  snprintf(buf, sizeof(buf), "%u%s", n, suffix);
  return buf;
}

static bool isBright(uint16_t c) {
  int r = (c >> 11) << 3, g = ((c >> 5) & 0x3F) << 2, b = (c & 0x1F) << 3;
  return (r * 3 + g * 6 + b) / 10 > 100;
}

// Biggest text size (up to `most`) that fits in w x h
static uint8_t fit(const char* s, int w, int h, uint8_t most) {
  uint8_t size = most;
  while (size > 1 && (inkWidth(s, size) > w || inkHeight(size) > h)) size--;
  return size;
}

static bool myTurn();

static void sendGuess(uint32_t now) {
  GuessMsg m = {};
  m.hdr.type = MsgType::GUESS;
  m.hdr.remoteId = linkId();
  m.qNo = classState.qNo;
  m.guessSeq = guessSeq;
  m.guess = guessValue;
  radioSend(linkMasterMac(), m);  // unicast; resent until the QUESTION shows it
  guessSentAt = now;
}

static void sendAnswer(uint32_t now) {
  AnswerMsg m = {};
  m.hdr.type = MsgType::ANSWER;
  m.hdr.remoteId = linkId();
  m.qNo = classState.qNo;
  m.answer = classState.answer;
  radioSend(linkMasterMac(), m);  // unicast: ESP-NOW retries too
  sentAt = now;
}

// ---------- Drawing ----------

// Confidence check results: thanks, the class chart (anonymous), our own choice
static void drawCheckResults() {
  Adafruit_ST7789& tft = lcd();
  tft.fillRect(0, BODY_Y, SCREEN_W, BODY_H, ST77XX_BLACK);
  displayTextInBox(0, BODY_Y + 2, SCREEN_W, 28, "Thanks! The class:", ST77XX_WHITE, 2);
  const AnswerSet& a = answerSet(set);
  const int m = 10, gap = 8, n = min<int>(a.count, 5);
  int w = (SCREEN_W - 2 * m - (n - 1) * gap) / n;
  int barTop = BODY_Y + 50, barBottom = BODY_Y + 124;
  uint8_t most = 1;
  for (int i = 0; i < n; i++) most = max(most, tally[i]);
  for (int i = 0; i < n; i++) {
    int x = m + i * (w + gap);
    int h = (barBottom - barTop) * tally[i] / most;
    int barW = min(w - 16, 60);
    tft.fillRect(x + (w - barW) / 2, barBottom - h, barW, h, a.colours[i]);
    char num[4];
    snprintf(num, sizeof(num), "%u", tally[i]);
    displayTextInBox(x, barBottom - h - 18, w, 16, num, ST77XX_WHITE, 2);
    uint8_t size = 3;
    while (size > 1 && inkWidth(a.labels[i], size) > w - 4) size--;
    displayTextInBox(x, barBottom + 4, w, 22, a.labels[i], a.colours[i], size);
  }
  char mine[28];
  if (answered() && classState.answer < n) {
    snprintf(mine, sizeof(mine), "You: %s", isConfidence() ? CONFIDENCE_WORDS[classState.answer]
                                                           : a.labels[classState.answer]);
  } else {
    snprintf(mine, sizeof(mine), "You didn't answer");
  }
  displayTextInBox(0, BODY_END - 24, SCREEN_W, 22, mine, ST77XX_CYAN, 2);
}

static void drawBoxes() {
  Adafruit_ST7789& tft = lcd();
  const AnswerSet& s = answerSet(set);
  bool locked = answered() || phase != QuizPhase::OPEN;
  int n = s.count;
  int w = (SCREEN_W - 2 * BOX_M - (n - 1) * BOX_GAP) / n;

  for (int i = 0; i < n; i++) {
    int x = BOX_M + i * (w + BOX_GAP);
    bool chosen = answered() ? i == classState.answer : (!locked && i == selected);
    uint16_t c = (locked && !chosen) ? COL_DARK_GREY : s.colours[i];
    uint16_t text;
    tft.fillRoundRect(x, BOX_Y, w, BOX_H, 8, chosen ? c : ST77XX_BLACK);
    if (chosen) {
      text = isBright(c) ? ST77XX_BLACK : ST77XX_WHITE;
    } else {
      for (int k = 0; k < 3; k++) tft.drawRoundRect(x + k, BOX_Y + k, w - 2 * k, BOX_H - 2 * k, 8, c);
      text = c;
    }
    displayTextInBox(x, BOX_Y, w, BOX_H, s.labels[i], text, fit(s.labels[i], w - 12, BOX_H - 30, 6));
  }
}

static void message(const char* text, uint16_t colour) {
  lcd().fillRect(0, MSG_Y, SCREEN_W, MSG_H, ST77XX_BLACK);
  displayTextInBox(0, MSG_Y, SCREEN_W, MSG_H, text, colour, fit(text, SCREEN_W - 8, MSG_H, 3));
}

// "You: 5 points" at the bottom of the reveal. Points arrive just after the
// reveal, so this line redraws by itself when they change.
static int shownPoints() { return isGroupChoice() ? myGroupScore() : myScore(); }

static void drawMyPoints(uint16_t bg) {
  drawnScore = shownPoints();
  char buf[32];
  if (elim == ELIM_ON && noneOut) {  // elimination: say how it stands instead
    snprintf(buf, sizeof(buf), "All wrong: nobody out!");
  } else if (elim == ELIM_ON) {
    snprintf(buf, sizeof(buf), "Still in! %u left", elimLeft);
  } else {
    snprintf(buf, sizeof(buf), "%s: %u point%s", isGroupChoice() ? "Group" : "You", drawnScore,
             drawnScore == 1 ? "" : "s");
  }
  int y = BODY_END - 26;
  lcd().fillRect(0, y, SCREEN_W, 24, bg);
  displayTextInBox(0, y, SCREEN_W, 24, buf, bg == ST77XX_BLACK ? ST77XX_CYAN : ST77XX_BLACK, 2);
}

static void drawReveal() {
  Adafruit_ST7789& tft = lcd();
  const AnswerSet& s = answerSet(set);
  const char* right = correct < s.count ? s.labels[correct] : "?";
  char line[24];
  snprintf(line, sizeof(line), "Answer: %s", right);

  if (answered() && classState.answer == correct) {
    tft.fillRect(0, BODY_Y, SCREEN_W, BODY_H, ST77XX_GREEN);
    displayTextInBox(0, BODY_Y + 20, SCREEN_W, 70, "Correct!", ST77XX_BLACK, 6);
    displayTextInBox(0, BODY_Y + 100, SCREEN_W, 40, line, ST77XX_BLACK, fit(line, SCREEN_W - 8, 40, 4));
    drawMyPoints(ST77XX_GREEN);
    return;
  }
  tft.fillRect(0, BODY_Y, SCREEN_W, BODY_H, ST77XX_BLACK);
  displayTextInBox(0, BODY_Y + 10, SCREEN_W, 36, answered() ? "Not this time" : "The answer was",
                   ST77XX_WHITE, 3);
  uint16_t c = correct < s.count ? s.colours[correct] : ST77XX_WHITE;
  displayTextInBox(0, BODY_Y + 56, SCREEN_W, 60, right, c, fit(right, SCREEN_W - 8, 60, 7));
  char chose[28];
  bool g = isGroupChoice();
  if (answered()) snprintf(chose, sizeof(chose), "%s chose: %s", g ? "Your group" : "You", s.labels[classState.answer]);
  else snprintf(chose, sizeof(chose), g ? "Your group didn't answer" : "You didn't answer");
  displayTextInBox(0, BODY_Y + 124, SCREEN_W, 24, chose, COL_HINT, 2);
  drawMyPoints(ST77XX_BLACK);
}

// ---------- Timer bar ----------

static void drawTimer(uint32_t now) {
  Adafruit_ST7789& tft = lcd();
  int32_t left = (int32_t)(timerEndsAt - now);
  if (left < 0) left = 0;
  int w = (int)((uint64_t)BAR_W * left / timerTotalMs);
  int secs = (left + 999) / 1000;
  uint16_t colour = secs <= 5 ? ST77XX_ORANGE : ST77XX_CYAN;

  if (drawnBarW < 0) tft.fillRect(0, BODY_Y, SCREEN_W, TIMER_H + 4, ST77XX_BLACK);  // strip
  if (drawnBarW < 0 || colour != drawnBarColour || w > drawnBarW) {
    tft.fillRect(BAR_X, TIMER_Y, w, TIMER_H, colour);
    tft.fillRect(BAR_X + w, TIMER_Y, BAR_W - w, TIMER_H, COL_DARK_GREY);
  } else if (w < drawnBarW) {
    tft.fillRect(BAR_X + w, TIMER_Y, drawnBarW - w, TIMER_H, COL_DARK_GREY);  // just the shrink
  }
  drawnBarW = w;
  drawnBarColour = colour;

  if (secs != drawnSecs) {
    drawnSecs = secs;
    char buf[6];
    snprintf(buf, sizeof(buf), "%d", secs);
    tft.fillRect(BAR_X + BAR_W + 2, BODY_Y, SCREEN_W - BAR_X - BAR_W - 2, TIMER_H + 4, ST77XX_BLACK);
    displayText(SCREEN_W - 4 - textWidth(buf, 2), TIMER_Y - 1, buf, colour, 2);
  }
}

// ---------- Fastest finger drawing ----------

static void clearBody(uint16_t c) { lcd().fillRect(0, BODY_Y, SCREEN_W, BODY_H, c); }

static void bigLine(int y, int h, const char* text, uint16_t colour, uint8_t most) {
  displayTextInBox(0, y, SCREEN_W, h, text, colour, fit(text, SCREEN_W - 8, h, most));
}

static void drawTooEarly() {
  clearBody(ST77XX_BLACK);
  bigLine(BODY_Y + 20, 50, "Too early!", ST77XX_ORANGE, 5);
  bigLine(BODY_Y + 86, 30, "Out for this one", ST77XX_WHITE, 3);
  bigLine(BODY_Y + 130, 24, "Wait for GO next time", COL_HINT, 2);
}

// Our place in the queue, on the bottom line of someone else's turn
static void drawMyLine(int y) {
  char buf[28];
  int place = myPlace();
  const char* text = nullptr;
  uint16_t colour = COL_HINT;
  bool group = kind == QuizKind::BUZZ_GROUP;
  if (falseStart()) {
    text = "Too early this time";
  } else if (place >= 0 && place < turnIndex) {
    text = "Not this time";
  } else if (place >= 0 && place == turnIndex + 1) {
    text = group ? "Your group is next!" : "You're next!";
    colour = ST77XX_YELLOW;
  } else if (place > turnIndex) {
    snprintf(buf, sizeof(buf), "%s %s in line", group ? "Your group:" : "You're", ordinal(place - turnIndex + 1));
    text = buf;
    colour = ST77XX_CYAN;
  } else if (pressed()) {
    text = "You're in the line";
    colour = ST77XX_CYAN;
  } else if (canPress()) {
    text = "Press if you know it!";
    colour = ST77XX_GREEN;
  }
  if (text) bigLine(y, 24, text, colour, 2);
}

static void drawBuzz() {
  char name[12];
  bool group = kind == QuizKind::BUZZ_GROUP;

  if (group && classState.group == 0 && phase != QuizPhase::REVEAL) {
    clearBody(ST77XX_BLACK);
    bigLine(BODY_Y + 30, 40, "Fastest group", ST77XX_CYAN, 3);
    bigLine(BODY_Y + 90, 24, "You're not in a group", COL_HINT, 2);
    return;
  }

  switch (phase) {
    case QuizPhase::ARMED:
      if (falseStart()) return drawTooEarly();
      clearBody(ST77XX_BLACK);
      bigLine(BODY_Y + 16, 50, "Get ready...", ST77XX_CYAN, 5);
      bigLine(BODY_Y + 80, 24, "Listen to the question", COL_HINT, 2);
      bigLine(BODY_Y + 120, 30, "Press after GO!", ST77XX_WHITE, 3);
      return;

    case QuizPhase::OPEN:
    case QuizPhase::TURN:
      if (falseStart()) return drawTooEarly();
      if (hasTurn() && isMe(order[turnIndex])) {  // our turn: yellow, or our group's colour
        uint16_t bg = ST77XX_YELLOW;
        if (group) {
          const GroupInfo& g = groupInfo(classState.group);
          bg = lcd().color565(g.r, g.g, g.b);
        }
        uint16_t ink = isBright(bg) ? ST77XX_BLACK : ST77XX_WHITE;
        clearBody(bg);
        bigLine(BODY_Y + 24, 60, group ? "Your group!" : "Your turn!", ink, 5);
        bigLine(BODY_Y + 100, 36, "Answer now", ink, 3);
        return;
      }
      if (hasTurn()) {  // someone else's turn
        clearBody(ST77XX_BLACK);
        uint8_t who = order[turnIndex];
        bigLine(BODY_Y + 14, 56, whoName(who, name, sizeof(name)), whoColour(who), 6);
        bigLine(BODY_Y + 78, 30, "is answering", ST77XX_WHITE, 3);
        drawMyLine(BODY_Y + 130);
        return;
      }
      if (tooLate) {
        clearBody(ST77XX_BLACK);
        bigLine(BODY_Y + 40, 40, "Too late, sorry", ST77XX_ORANGE, 3);
        return;
      }
      if (!hadTurn() && (pressed() || myPlace() >= 0)) {  // pressed, waiting for the teacher
        clearBody(ST77XX_BLACK);
        bigLine(BODY_Y + 30, 50, group && !pressed() ? "Group pressed!" : "Pressed!", ST77XX_CYAN, 5);
        bigLine(BODY_Y + 110, 24, acked ? "Wait for the teacher" : "Sending...", COL_HINT, 2);
        return;
      }
      if (isPrivate() && phase == QuizPhase::OPEN) {  // private: a volunteer, not a race
        clearBody(ST77XX_BLACK);
        bigLine(BODY_Y + 20, 50, "Who knows?", ST77XX_CYAN, 5);
        bigLine(BODY_Y + 90, 36, "Press to answer", ST77XX_WHITE, 3);
        return;
      }
      if (phase == QuizPhase::TURN) {  // nobody's turn: open for more presses
        clearBody(ST77XX_BLACK);
        bigLine(BODY_Y + 24, 50, "Anyone else?", ST77XX_WHITE, 4);
        drawMyLine(BODY_Y + 100);
        return;
      }
      clearBody(ST77XX_GREEN);  // GO!
      bigLine(BODY_Y + 10, 90, "GO!", ST77XX_BLACK, 10);
      bigLine(BODY_Y + 110, 36, "Press now!", ST77XX_BLACK, 3);
      return;

    case QuizPhase::REVEAL:
      if (revealIsWin()) {
        clearBody(ST77XX_GREEN);
        bigLine(BODY_Y + 20, 70, "Correct!", ST77XX_BLACK, 6);
        bigLine(BODY_Y + 100, 36, group ? "Your group got it!" : "You got it!", ST77XX_BLACK, 3);
        drawMyPoints(ST77XX_GREEN);
        return;
      }
      clearBody(ST77XX_BLACK);
      if (correct == NO_CORRECT) {
        bigLine(BODY_Y + 30, 50, "Nobody got it", ST77XX_WHITE, 4);
      } else {
        bigLine(BODY_Y + 14, 60, whoName(correct, name, sizeof(name)), whoColour(correct), 6);
        bigLine(BODY_Y + 84, 36, "got it!", ST77XX_GREEN, 4);
      }
      drawMyPoints(ST77XX_BLACK);
      return;

    default:
      break;
  }
}

// ---------- Elimination drawing ----------

static void drawOut() {
  clearBody(COL_DARK_GREY);
  bigLine(BODY_Y + 16, 50, "You're out", ST77XX_WHITE, 5);
  bigLine(BODY_Y + 80, 30, "Watch and cheer!", ST77XX_YELLOW, 3);
  char buf[24];
  snprintf(buf, sizeof(buf), "%u still in", elimLeft);
  bigLine(BODY_Y + 130, 24, buf, ST77XX_WHITE, 2);
}

static void drawElimOver() {
  if (amIn()) {
    clearBody(ST77XX_GREEN);
    bigLine(BODY_Y + 14, 70, "Winner!", ST77XX_BLACK, 6);
    bigLine(BODY_Y + 96, 30, elimLeft > 1 ? "You all made it!" : "Last one standing!",
            ST77XX_BLACK, 3);
    drawMyPoints(ST77XX_GREEN);
    return;
  }
  clearBody(ST77XX_BLACK);
  char buf[24];
  uint8_t winner = 0;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++)
    if (maskHas(inMask, id)) winner = id;
  if (elimLeft == 1) snprintf(buf, sizeof(buf), "%s wins!", remoteLabel(winner));
  else snprintf(buf, sizeof(buf), "%u winners!", elimLeft);
  bigLine(BODY_Y + 30, 50, "Game over", ST77XX_WHITE, 4);
  bigLine(BODY_Y + 90, 40, buf, ST77XX_GREEN, 4);
}

// ---------- Number guess drawing ----------

// Digit boxes, e.g. [2][5][_]; cursor (-1 = none) is filled in `colour`
static void drawDigits(int y, const char* digits, int cursor, uint16_t colour, uint16_t bg) {
  Adafruit_ST7789& tft = lcd();
  const int w = 56, gap = 12, h = 66;
  int n = numDigits;
  int x0 = (SCREEN_W - n * w - (n - 1) * gap) / 2;
  for (int i = 0; i < n; i++) {
    int x = x0 + i * (w + gap);
    bool on = i == cursor;
    tft.fillRoundRect(x, y, w, h, 8, on ? colour : bg);
    for (int k = 0; k < 3; k++) tft.drawRoundRect(x + k, y + k, w - 2 * k, h - 2 * k, 8, colour);
    char d[2] = {digits ? digits[i] : '?', 0};
    displayTextInBox(x, y, w, h, d, on ? bg : colour, 6);
  }
}

static void numberText(uint16_t v, char* out) {  // with leading zeros, numDigits long
  for (int i = numDigits - 1; i >= 0; i--) {
    out[i] = '0' + v % 10;
    v /= 10;
  }
  out[numDigits] = 0;
}

static void drawRange(int y, uint16_t colour) {
  char buf[32];
  snprintf(buf, sizeof(buf), "It's between %u and %u", numLow, numHigh);
  bigLine(y, 22, buf, colour, 2);
}

static void drawNumber() {
  char name[12], num[6], buf[32];
  switch (phase) {
    case QuizPhase::ARMED:
      if (falseStart()) return drawTooEarly();
      clearBody(ST77XX_BLACK);
      bigLine(BODY_Y + 4, 30, "Number guess", ST77XX_CYAN, 3);
      drawDigits(BODY_Y + 40, nullptr, -1, ST77XX_CYAN, ST77XX_BLACK);
      bigLine(BODY_Y + 120, 24, "Listen to the question", COL_HINT, 2);
      bigLine(BODY_Y + 146, 24, "Press after GO!", ST77XX_WHITE, 2);
      return;

    case QuizPhase::OPEN:
    case QuizPhase::TURN:
      if (falseStart()) return drawTooEarly();
      if (myTurn()) {  // dial our guess
        clearBody(ST77XX_YELLOW);
        bigLine(BODY_Y + 4, 30, guessSent ? "Sending..." : "Your guess!", ST77XX_BLACK, 3);
        for (int i = 0; i < numDigits; i++) num[i] = '0' + guessDigits[i];
        drawDigits(BODY_Y + 40, num, guessSent ? -1 : guessCursor, ST77XX_BLACK, ST77XX_YELLOW);
        drawRange(BODY_Y + 120, ST77XX_BLACK);
        return;
      }
      clearBody(ST77XX_BLACK);
      if (hasTurn()) {
        snprintf(buf, sizeof(buf), "%s is guessing", whoName(order[turnIndex], name, sizeof(name)));
        bigLine(BODY_Y + 4, 30, buf, ST77XX_WHITE, 3);
        drawDigits(BODY_Y + 40, nullptr, -1, COL_HINT, ST77XX_BLACK);
        drawRange(BODY_Y + 116, ST77XX_WHITE);
        drawMyLine(BODY_Y + 144);
        return;
      }
      if (tooLate) {
        bigLine(BODY_Y + 40, 40, "Too late, sorry", ST77XX_ORANGE, 3);
        return;
      }
      if (!hadTurn() && (pressed() || myPlace() >= 0)) {
        bigLine(BODY_Y + 24, 50, "Pressed!", ST77XX_CYAN, 5);
        bigLine(BODY_Y + 90, 24, acked ? "Wait for your turn" : "Sending...", COL_HINT, 2);
        drawRange(BODY_Y + 130, ST77XX_WHITE);
        return;
      }
      if (phase == QuizPhase::TURN) {
        bigLine(BODY_Y + 24, 50, "Anyone else?", ST77XX_WHITE, 4);
        drawMyLine(BODY_Y + 90);
        drawRange(BODY_Y + 130, ST77XX_WHITE);
        return;
      }
      clearBody(ST77XX_GREEN);  // GO!
      bigLine(BODY_Y + 6, 70, "GO!", ST77XX_BLACK, 8);
      bigLine(BODY_Y + 84, 30, "Press to guess!", ST77XX_BLACK, 3);
      drawRange(BODY_Y + 130, ST77XX_BLACK);
      return;

    case QuizPhase::GUESSED: {
      clearBody(ST77XX_BLACK);
      bool mine = lastWho == linkId();
      if (mine) snprintf(buf, sizeof(buf), "You guessed");
      else snprintf(buf, sizeof(buf), "%s guessed", remoteLabel(lastWho));
      bigLine(BODY_Y + 2, 26, buf, ST77XX_WHITE, 3);
      numberText(lastGuess, num);
      drawDigits(BODY_Y + 32, num, -1, ST77XX_WHITE, ST77XX_BLACK);
      bool higher = lastResult == GUESS_HIGHER;
      uint16_t c = higher ? ST77XX_CYAN : ST77XX_ORANGE;
      // An arrow, then the word
      Adafruit_ST7789& tft = lcd();
      int ay = BODY_Y + 104, ax = 46;
      if (higher) tft.fillTriangle(ax, ay + 34, ax + 20, ay + 2, ax + 40, ay + 34, c);
      else tft.fillTriangle(ax, ay + 2, ax + 20, ay + 34, ax + 40, ay + 2, c);
      displayTextInBox(ax + 44, ay, SCREEN_W - ax - 60, 38, higher ? "HIGHER" : "LOWER", c, 5);
      drawRange(BODY_Y + 148, COL_HINT);
      return;
    }

    case QuizPhase::REVEAL:
      numberText(numSecret, num);
      if (revealIsWin()) {
        clearBody(ST77XX_GREEN);
        bigLine(BODY_Y + 2, 36, "Correct!", ST77XX_BLACK, 4);
        drawDigits(BODY_Y + 44, num, -1, ST77XX_BLACK, ST77XX_GREEN);
        drawMyPoints(ST77XX_GREEN);
        return;
      }
      clearBody(ST77XX_BLACK);
      if (correct == NO_CORRECT) snprintf(buf, sizeof(buf), "It was");
      else snprintf(buf, sizeof(buf), "%s got it!", remoteLabel(correct));
      bigLine(BODY_Y + 2, 36, buf, correct == NO_CORRECT ? ST77XX_WHITE : ST77XX_GREEN, 4);
      drawDigits(BODY_Y + 44, num, -1, ST77XX_YELLOW, ST77XX_BLACK);
      drawMyPoints(ST77XX_BLACK);
      return;

    default:
      break;
  }
}

static void draw() {
  needDraw = false;
  drawnScore = -1;
  bool live = phase != QuizPhase::NONE && phase != QuizPhase::CANCELLED;
  if (elim == ELIM_OVER) {
    drawElimOver();
    displayFooter("Hold: menu");
    return;
  }
  if (amOut() && live) {
    drawOut();
    displayFooter("Hold: menu");
    return;
  }
  bool buzzPhase = isBuzz() && phase != QuizPhase::NONE && phase != QuizPhase::CANCELLED;
  if (buzzPhase && isNumber()) {
    drawNumber();
    if (myTurn() && !guessSent) {
      displayFooter(guessCursor + 1 < numDigits ? "Turn: digit Arcade: next"
                                                : "Turn: digit Arcade: send");
    } else {
      displayFooter(canPress() ? "Arcade: press!" : "Hold: menu");
    }
    return;
  }
  if (buzzPhase) {
    drawBuzz();
    displayFooter(canPress() ? "Arcade: press!" : "Hold: menu");
    if (timerShown()) {
      drawnBarW = -1;
      drawnSecs = -1;
      drawTimer(millis());
    }
    return;
  }
  bool group = isGroupChoice();
  if (isCheck() && phase == QuizPhase::CLOSED) {
    drawCheckResults();
    displayFooter("Hold: menu");
    return;
  }
  if (isCheck() && phase == QuizPhase::OPEN) {
    lcd().fillRect(0, BODY_Y, SCREEN_W, BODY_H, ST77XX_BLACK);
    displayTextInBox(0, BODY_Y + 2, SCREEN_W, 18, isPoll() ? "Vote!" : "How sure are you?",
                     COL_HINT, 2);
    drawBoxes();
    if (!answered()) {
      if (isPoll()) message("Pick one, it's anonymous", ST77XX_WHITE);
      else message(CONFIDENCE_WORDS[selected], CONFIDENCE.colours[selected]);  // the number's word
    } else {
      message(acked ? "Thanks!" : "Sending...", acked ? ST77XX_GREEN : ST77XX_CYAN);
    }
    displayFooter(answered() ? "Hold: menu"
                             : isPoll() ? "Turn: choose  Arcade: vote" : "Turn: choose  Arcade: send");
    return;
  }
  switch (phase) {
    case QuizPhase::OPEN:
    case QuizPhase::CLOSED:
      lcd().fillRect(0, BODY_Y, SCREEN_W, BODY_H, ST77XX_BLACK);
      if (noGroup()) {
        displayTextInBox(0, BODY_Y + 30, SCREEN_W, 40, "Group challenge", ST77XX_CYAN, 3);
        displayTextInBox(0, BODY_Y + 90, SCREEN_W, 24, "You're not in a group", COL_HINT, 2);
        break;
      }
      drawBoxes();
      if (tooLate)                            message("Too late, sorry", ST77XX_ORANGE);
      else if (phase == QuizPhase::CLOSED)    message("Answers closed", COL_HINT);
      else if (!answered() && timeUp(millis())) message("Time's up!", ST77XX_ORANGE);
      else if (!answered())                   message(group ? "Your group's answer?" : "Pick your answer", ST77XX_WHITE);
      else if (acked)                         message(group ? "Group answer in!" : "Answer in!", ST77XX_GREEN);
      else                                    message("Sending...", ST77XX_CYAN);
      break;
    case QuizPhase::REVEAL:
      drawReveal();
      break;
    default:  // no question yet, or the teacher cancelled it
      lcd().fillRect(0, BODY_Y, SCREEN_W, BODY_H, ST77XX_BLACK);
      displayTextInBox(0, BODY_Y + 30, SCREEN_W, 50, "Get ready!", ST77XX_CYAN, 5);
      displayTextInBox(0, BODY_Y + 100, SCREEN_W, 30, "Waiting for the question", COL_HINT, 2);
      break;
  }
  bool choosing = phase == QuizPhase::OPEN && !answered() && !noGroup() && !timeUp(millis());
  displayFooter(choosing ? "Turn: choose  Arcade: lock" : "Hold: menu");
  if (timerShown()) {  // the full redraw wiped it
    drawnBarW = -1;
    drawnSecs = -1;
    drawTimer(millis());
  }
}

// ---------- Screen ----------

static void enter(uint32_t) { draw(); }

static void buzzEvent(const InputEvent& ev, uint32_t now) {
  bool press = ev.type == EventType::ENC_CLICK ||
               (ev.type == EventType::BTN_PRESS && ev.button == BTN_ARCADE);
  if (!press || !canPress()) return;
  if (phase == QuizPhase::ARMED) {
    classState.answer = FALSE_START;  // before GO: out for this round
    Serial.println("quiz: false start");
  } else {
    uint32_t ms = goKnown ? now - goAt : 0;
    classState.answer = ms > MAX_BUZZ_MS ? MAX_BUZZ_MS : ms;
    Serial.printf("quiz: pressed after %u ms\n", classState.answer);
  }
  acked = false;
  sendAnswer(now);
  needDraw = true;
}

// Our turn in a number guess: the knob sets the digit, arcade moves on; the
// last arcade sends the guess
static void guessEvent(const InputEvent& ev, uint32_t now) {
  bool press = ev.type == EventType::ENC_CLICK ||
               (ev.type == EventType::BTN_PRESS && ev.button == BTN_ARCADE);
  if (ev.type == EventType::ENC_RIGHT) {
    guessDigits[guessCursor] = (guessDigits[guessCursor] + 1) % 10;
  } else if (ev.type == EventType::ENC_LEFT) {
    guessDigits[guessCursor] = (guessDigits[guessCursor] + 9) % 10;
  } else if (press) {
    if (guessCursor + 1 < numDigits) {
      guessCursor++;
    } else {
      guessValue = 0;
      for (uint8_t i = 0; i < numDigits; i++) guessValue = guessValue * 10 + guessDigits[i];
      guessSent = true;
      sendGuess(now);
      Serial.printf("quiz: guessed %u\n", guessValue);
    }
  } else {
    return;
  }
  needDraw = true;
}

static void event(const InputEvent& ev, uint32_t now) {
  if (amOut() || elim == ELIM_OVER) return;  // out of the game: nothing to answer
  if (isNumber() && myTurn()) {
    if (!guessSent) guessEvent(ev, now);
    return;
  }
  if (isBuzz()) return buzzEvent(ev, now);
  if (phase != QuizPhase::OPEN || answered() || noGroup() || timeUp(now)) return;
  uint8_t n = answerSet(set).count;
  switch (ev.type) {
    case EventType::ENC_RIGHT: selected = (selected + 1) % n; break;
    case EventType::ENC_LEFT:  selected = (selected + n - 1) % n; break;
    case EventType::ENC_CLICK:
    case EventType::BTN_PRESS:
      if (ev.type == EventType::BTN_PRESS && ev.button != BTN_ARCADE) return;
      classState.answer = selected;  // locked in
      acked = false;
      sendAnswer(now);
      Serial.printf("quiz: answered %s\n", answerSet(set).labels[selected]);
      break;
    default:
      return;
  }
  needDraw = true;
}

static void update(uint32_t now) {
  if (timerShown() && !needDraw) {
    if (timeUp(now) && !timeUpShown) {  // 0: say so (the master closes answers too)
      timeUpShown = true;
      needDraw = true;
    } else {
      drawTimer(now);
    }
  }
  if (needDraw) {
    draw();
  } else if (drawnScore >= 0 && drawnScore != shownPoints()) {
    drawMyPoints(revealIsWin() ? ST77XX_GREEN : ST77XX_BLACK);
  }
}

// ---------- From the master ----------

void quizQuestion(const QuestionMsg& m, uint32_t now) {
  if (m.qNo == classState.qNo && m.step == classState.qStep) return;  // a resend we have
  if (m.qNo != classState.qNo) {  // a new question: start fresh
    classState.answer = NO_ANSWER;
    acked = false;
    tooLate = false;
    selected = m.kind == QuizKind::CONFIDENCE ? 2 : 0;  // a check starts in the middle (3)
    goKnown = false;
  }
  classState.qNo = m.qNo;
  classState.qStep = m.step;
  phase = m.phase;
  kind = m.kind;
  timerTotalMs = m.timerS ? m.timerS * 1000UL : 0;
  timerEndsAt = now + m.timeLeftMs;
  timeUpShown = false;
  if (phase == QuizPhase::OPEN) tooLate = false;  // reopened (undo): they can answer now
  set = (m.answerSet < NUM_ANSWER_SETS || m.answerSet == CONFIDENCE_SET) ? m.answerSet : 0;
  memcpy(tally, m.tally, sizeof(tally));
  correct = m.correct;

  if (isGroupChoice() && classState.group >= 1 && classState.group <= MAX_GROUPS) {
    // A teammate answered first: that's our group's answer, locked in
    uint8_t ga = m.groupAnswer[classState.group];
    if (ga != 0xFF) {
      classState.answer = ga;
      acked = true;
      tooLate = false;
    }
  }

  elim = m.elim;
  memcpy(inMask, m.inMask, sizeof(inMask));
  elimLeft = m.left;
  noneOut = m.noneOut;

  if (m.kind == QuizKind::NUMBER) {
    numDigits = m.digits >= 1 && m.digits <= 4 ? m.digits : 3;
    numLow = m.low;
    numHigh = m.high;
    lastGuess = m.lastGuess;
    lastWho = m.lastWho;
    lastResult = m.lastResult;
    numSecret = m.secret;
    if (m.guessSeq != guessSeq) {  // a new turn: start dialling from the lowest still possible
      guessSeq = m.guessSeq;
      guessSent = false;
      guessCursor = 0;
      uint16_t v = numLow;
      for (int i = numDigits - 1; i >= 0; i--) {
        guessDigits[i] = v % 10;
        v /= 10;
      }
    }
  }

  if (isBuzz()) {
    turnIndex = m.turnIndex;
    orderLen = m.orderLen > BUZZ_ORDER ? BUZZ_ORDER : m.orderLen;
    memcpy(order, m.order, orderLen);
    if (phase == QuizPhase::ARMED) {
      // Back before GO (the teacher pressed GO too soon and undid it):
      // presses are forgotten, false starts stay out
      if (!falseStart()) {
        classState.answer = NO_ANSWER;
        acked = false;
      }
      goKnown = false;
    } else if ((phase == QuizPhase::OPEN || phase == QuizPhase::TURN) && !goKnown) {
      goAt = now - m.sinceGoMs;  // a late copy of GO still starts the clock at the real GO
      goKnown = true;
    }
  }
  Serial.printf("quiz: question %u step %u phase %u\n", m.qNo, m.step, (unsigned)m.phase);
  needDraw = true;
  // A check has its own screen (title CHECK); everything else is the quiz
  const Screen* target = isPoll() ? &pollScreen : isConfidence() ? &checkScreen : &quizScreen;
  if (uiCurrent() != target) uiShow(target, now);
}

void quizAck(const AnswerAckMsg& m) {
  if (m.qNo != classState.qNo) return;
  if (m.accepted) {
    // What the master has: the first answer counts. Also how a remote that
    // restarted mid-question gets back the answer it had locked in.
    if (acked && classState.answer == m.answer) return;
    acked = true;
    classState.answer = m.answer;
  } else {
    if (classState.answer == NO_ANSWER) return;
    tooLate = true;
    classState.answer = NO_ANSWER;
  }
  needDraw = true;
}

static bool myTurn() { return isNumber() && hasTurn() && isMe(order[turnIndex]); }

void quizTick(uint32_t now) {
  if (guessSent && myTurn() && now - guessSentAt >= RESEND_MS) sendGuess(now);
  bool open = phase == QuizPhase::OPEN || phase == QuizPhase::ARMED || phase == QuizPhase::TURN;
  if (open && answered() && !acked && now - sentAt >= RESEND_MS) sendAnswer(now);
}

bool quizInProgress() {
  return phase == QuizPhase::OPEN || phase == QuizPhase::CLOSED || phase == QuizPhase::ARMED ||
         phase == QuizPhase::TURN || phase == QuizPhase::GUESSED;
}

bool quizLed(uint8_t& r, uint8_t& g, uint8_t& b) {
  if (uiCurrent() != &quizScreen && uiCurrent() != &checkScreen && uiCurrent() != &pollScreen)
    return false;
  if (isBuzz() && hasTurn() && isMe(order[turnIndex])) {
    if (kind == QuizKind::BUZZ_GROUP) {  // the whole group lights up in its colour
      const GroupInfo& gi = groupInfo(classState.group);
      r = gi.r; g = gi.g; b = gi.b;
    } else {
      r = 255; g = 200; b = 0;  // steady yellow: "Your turn!"
    }
    return true;
  }
  if (elim == ELIM_OVER) {  // won the elimination game: green
    if (!amIn()) return false;
    r = 0; g = 200; b = 0;
    return true;
  }
  if (phase != QuizPhase::REVEAL || !revealIsWin()) return false;
  r = 0; g = 200; b = 0;  // steady green: "Correct!"
  return true;
}

const Screen quizScreen = {"QUIZ", enter, event, update};
const Screen checkScreen = {"CHECK", enter, event, update};  // same screen, its own title
const Screen pollScreen = {"POLL", enter, event, update};
