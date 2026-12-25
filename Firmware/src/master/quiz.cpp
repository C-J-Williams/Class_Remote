#include "master/quiz.h"

#include <Arduino.h>

#include "master/roster.h"
#include "master/scores.h"

using namespace proto;

static constexpr uint32_t BUZZ_WINDOW_MS = 250;  // wait for slower packets before ranking
static constexpr uint32_t ORDER_SEND_MS  = 150;  // a new press: tell the class at most this often

// What the master is showing, and what the remotes should be showing.
struct QuizState {
  QuizStage stage;
  QuizPhase phase;    // what the remotes are told
  uint8_t correct;    // choice: right answer; buzz: who got it
  uint16_t shownNo;
  uint8_t turnIndex;  // buzz: whose turn in order[]
  // Number guess (kept here so undo puts a guess back)
  uint16_t low, high;
  uint16_t lastGuess;
  uint8_t lastWho;
  uint8_t lastResult;
};

static QuizState cur = {QuizStage::SETUP, QuizPhase::NONE, NO_CORRECT, 0, 0};
static QuizKind kind = QuizKind::CHOICE;
static uint8_t set = DEFAULT_ANSWER_SET;
static uint16_t qNo = 0;    // radio number of this question, 0 = none yet
static uint8_t step = 0;    // counts every change the remotes must see
static uint16_t answers[MAX_REMOTES + 1];

// Fastest finger
struct BuzzEntry {
  uint8_t who;  // remote ID, or group number
  uint16_t ms;  // its time from GO
};
static BuzzEntry order[MAX_REMOTES];
static uint8_t orderLen = 0;
static uint32_t goAt = 0;
static uint32_t windowEndsAt = 0;  // 0 = not collecting
static bool sendWanted = false;
static uint32_t sentAt = 0;

static uint8_t groupAnswer[MAX_GROUPS + 1];  // group challenge: 0xFF = none yet
static constexpr uint8_t NO_GROUP_ANSWER = 0xFF;

// Answer timer
static uint8_t timerSetting = 0;  // seconds, for the next question
static uint8_t qTimerS = 0;       // this question's
static uint32_t deadline = 0;     // 0 = not running

static bool isBuzz() {
  return kind == QuizKind::BUZZ || kind == QuizKind::BUZZ_GROUP || kind == QuizKind::PRIVATE ||
         kind == QuizKind::NUMBER;
}
static bool isNumber() { return kind == QuizKind::NUMBER; }

// Number guess
static uint8_t numDigits = 3;
static uint16_t numSecret = 0;
static uint8_t guessSeq = 0;  // new for every turn: a guess must carry it

// Elimination game
static bool elimOn = false;
static bool elimOver = false;
static bool inGame[MAX_REMOTES + 1];
static bool hadGo[MAX_REMOTES + 1];       // random: had a turn this time round
static bool outThisQ[MAX_REMOTES + 1];    // went out on this reveal (for undo)
static bool elimNoneOut = false;
static bool elimWinners[MAX_REMOTES + 1]; // given +1 for winning (for undo)
static bool elimAsking = false;           // quizStart called from quizElimAsk

static uint8_t elimLeft() {
  uint8_t n = 0;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) n += inGame[id];
  return n;
}
static bool lastWrong[MAX_REMOTES + 1];  // the last multiple choice revealed: got it wrong
static bool isGroupChoice() { return kind == QuizKind::CHOICE_GROUP; }
static bool windowOpen() { return windowEndsAt != 0; }

const char* quizTypeName(uint8_t type) {
  if (type == TYPE_BUZZ) return "Fastest";  // short: "< Fastest finger >" was too wide
  if (type == TYPE_PRIVATE) return "Private";
  if (type == TYPE_NUMBER) return "Number";
  return answerSet(type).name;
}

// ---------- Points ----------
// +1 to everyone right (choice) or to whoever got it (buzz), given on the
// reveal. Undoing the reveal takes them back (to the group they were given
// to, even if groups were dealt since).
static bool pointsGiven = false;
static bool awarded[MAX_REMOTES + 1];
static uint8_t awardedGroup[MAX_REMOTES + 1];
static uint8_t awardedTeam = 0;  // fastest group: the group that got it
static bool awardedTeams[MAX_GROUPS + 1];  // group challenge: groups that got it

// ---------- Elimination: outs on the reveal ----------

static void applyOuts() {
  memset(outThisQ, 0, sizeof(outThisQ));
  memset(elimWinners, 0, sizeof(elimWinners));
  elimNoneOut = false;
  if (kind == QuizKind::CHOICE) {
    uint8_t wrong = 0, in = elimLeft();
    for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
      outThisQ[id] = inGame[id] && answers[id] != cur.correct;
      wrong += outThisQ[id];
    }
    if (wrong == in) {  // everyone still in got it wrong: nobody goes out
      memset(outThisQ, 0, sizeof(outThisQ));
      elimNoneOut = in > 0;
    }
  } else if (cur.correct == NO_CORRECT && cur.lastWho >= 1 && cur.lastWho <= MAX_REMOTES) {
    outThisQ[cur.lastWho] = inGame[cur.lastWho];  // marked wrong
  }
  for (uint8_t id = 1; id <= MAX_REMOTES; id++)
    if (outThisQ[id]) inGame[id] = false;
  if (elimLeft() == 1) {  // the last one standing wins
    for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
      if (!inGame[id]) continue;
      elimWinners[id] = true;
      scoreAdd(id, +1, rosterGroupOf(id));
      Serial.printf("quiz: elimination won by %u\n", id);
    }
    elimOver = true;
  }
  pointsGiven = true;  // so leaving the reveal (undo) puts them back
}

static void undoOuts() {
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    if (outThisQ[id]) inGame[id] = true;
    if (elimWinners[id]) scoreAdd(id, -1, rosterGroupOf(id));
    outThisQ[id] = false;
    elimWinners[id] = false;
  }
  elimOver = false;
  elimNoneOut = false;
  pointsGiven = false;
}

static void givePoints() {
  if (elimOn) return applyOuts();
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) awarded[id] = false;
  awardedTeam = 0;
  if (kind == QuizKind::CHOICE) {
    for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
      awarded[id] = answers[id] == cur.correct;
      lastWrong[id] = answers[id] != NO_ANSWER && !awarded[id];  // for a private follow-up
    }
  } else if ((kind == QuizKind::BUZZ || kind == QuizKind::PRIVATE || isNumber()) &&
             cur.correct <= MAX_REMOTES) {
    awarded[cur.correct] = true;
  } else if (kind == QuizKind::BUZZ_GROUP && cur.correct <= MAX_GROUPS) {
    awardedTeam = cur.correct;
    scoreAdd(0, +1, awardedTeam);
  } else if (isGroupChoice()) {
    for (uint8_t g = 1; g <= MAX_GROUPS; g++) {
      awardedTeams[g] = groupAnswer[g] == cur.correct;
      if (awardedTeams[g]) scoreAdd(0, +1, g);  // the group's points only
    }
  }
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    if (!awarded[id]) continue;
    awardedGroup[id] = rosterGroupOf(id);
    scoreAdd(id, +1, awardedGroup[id]);
  }
  pointsGiven = true;
}

static void takeBackPoints() {
  if (elimOn) return undoOuts();
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    if (awarded[id]) scoreAdd(id, -1, awardedGroup[id]);
    awarded[id] = false;
  }
  if (awardedTeam) scoreAdd(0, -1, awardedTeam);
  awardedTeam = 0;
  for (uint8_t g = 1; g <= MAX_GROUPS; g++) {
    if (awardedTeams[g]) scoreAdd(0, -1, g);
    awardedTeams[g] = false;
  }
  pointsGiven = false;
}

// ---------- Sending ----------

static constexpr uint8_t HISTORY = 12;
static QuizState history[HISTORY];
static uint8_t historyLen = 0;

// Question numbers start at a random value each boot, so a remote still holding
// a number from before a master restart can't mistake a new question for it.
static uint16_t newQuestionNo() {
  static uint16_t n = 0;
  if (n == 0) n = (uint16_t)random(1, 60000);
  if (++n == 0) n = 1;
  return n;
}

static void sendQuestion(uint8_t to) {
  QuestionMsg m = {};
  m.hdr.type = MsgType::QUESTION;
  m.hdr.remoteId = to;
  m.qNo = qNo;
  m.step = step;
  m.phase = cur.phase;
  m.kind = kind;
  m.answerSet = set;
  m.correct = cur.correct;
  if (deadline) {
    uint32_t now = millis();
    m.timerS = qTimerS;
    m.timeLeftMs = (int32_t)(deadline - now) > 0 ? deadline - now : 1;
  }
  if (isBuzz()) {
    if (cur.phase == QuizPhase::OPEN || cur.phase == QuizPhase::TURN) {
      uint32_t since = millis() - goAt;
      m.sinceGoMs = since > 60000 ? 60000 : since;
    }
    m.turnIndex = cur.turnIndex;
    // While new presses are being collected, don't show them yet
    uint8_t len = windowOpen() && orderLen > cur.turnIndex ? cur.turnIndex : orderLen;
    m.orderLen = len > BUZZ_ORDER ? BUZZ_ORDER : len;
    for (uint8_t i = 0; i < m.orderLen; i++) m.order[i] = order[i].who;
  }
  memcpy(m.groupAnswer, groupAnswer, sizeof(m.groupAnswer));
  if (isNumber()) {
    m.digits = numDigits;
    m.guessSeq = guessSeq;
    m.low = cur.low;
    m.high = cur.high;
    m.lastGuess = cur.lastGuess;
    m.lastWho = cur.lastWho;
    m.lastResult = cur.lastResult;
    if (cur.phase == QuizPhase::REVEAL) m.secret = numSecret;  // never before
  }
  if (elimOn && kind != QuizKind::CONFIDENCE && kind != QuizKind::POLL) {  // not on a check
    m.elim = elimOver ? ELIM_OVER : ELIM_ON;
    for (uint8_t id = 1; id <= MAX_REMOTES; id++)
      if (inGame[id]) m.inMask[id / 8] |= 1 << (id % 8);
    m.left = elimLeft();
    m.noneOut = elimNoneOut && cur.phase == QuizPhase::REVEAL;
  }
  if (cur.phase == QuizPhase::CLOSED || cur.phase == QuizPhase::REVEAL) {
    for (uint8_t i = 0; i < 5; i++) {  // the class chart, for the remotes
      uint8_t c = quizCountFor(i);
      m.tally[i] = c;
    }
  }
  radioSend(nullptr, m);
  if (to == ID_ALL) {
    sentAt = millis();
    sendWanted = false;
  }
}

static void sendAck(uint8_t id, bool accepted) {
  AnswerAckMsg m = {};
  m.hdr.type = MsgType::ANSWER_ACK;
  m.hdr.remoteId = id;
  m.qNo = qNo;
  m.answer = answers[id];
  m.accepted = accepted;
  radioSend(nullptr, m);
}

// ---------- Stages ----------

static void push() {
  if (historyLen == HISTORY) {  // full: forget the oldest
    memmove(history, history + 1, sizeof(QuizState) * (HISTORY - 1));
    historyLen--;
  }
  history[historyLen++] = cur;
}

// Change to `next`; tell the remotes if what they show has changed.
static void moveTo(const QuizState& next, uint32_t now) {
  bool remotesChange = next.phase != cur.phase || next.correct != cur.correct ||
                       next.turnIndex != cur.turnIndex || next.lastWho != cur.lastWho ||
                       next.lastGuess != cur.lastGuess || next.low != cur.low ||
                       next.high != cur.high;
  // Number guess: a new turn (or one given back by undo) needs a fresh guess
  if (isNumber() && next.stage == QuizStage::TURN &&
      (cur.stage != QuizStage::TURN || next.turnIndex != cur.turnIndex)) {
    if (++guessSeq == 0) guessSeq = 1;
    remotesChange = true;
  }
  bool revealing = cur.phase != QuizPhase::REVEAL && next.phase == QuizPhase::REVEAL;
  if (pointsGiven && next.phase != QuizPhase::REVEAL) takeBackPoints();  // undo of a reveal
  QuizStage before = cur.stage;
  cur = next;
  // The timer runs while answering (OPEN) or waiting for the first press (GO);
  // coming back to one of those (undo) starts it afresh.
  bool timed = cur.stage == QuizStage::OPEN || cur.stage == QuizStage::GO;
  if (!timed) deadline = 0;
  else if (before != cur.stage && qTimerS) {
    deadline = now + qTimerS * 1000UL;
    if (deadline == 0) deadline = 1;  // 0 means "not running"
  }
  if (revealing && qNo) givePoints();  // only when it becomes revealed, never twice
  if (remotesChange && qNo) {
    step++;
    sendQuestion(ID_ALL);
    rosterPingSoon(now);  // PONGs confirm it and catch anyone who missed it
  }
}

// Everything a new question (or check) starts with
static void beginQuestion(QuizKind k, uint8_t answerSetIndex, uint8_t timerS) {
  historyLen = 0;
  // Undoing the start cancels the question on the remotes
  push();
  history[0].phase = QuizPhase::CANCELLED;
  history[0].correct = NO_CORRECT;

  pointsGiven = false;  // the last question's points are kept for good
  qTimerS = timerS;
  deadline = 0;
  kind = k;
  set = answerSetIndex;
  qNo = newQuestionNo();
  step = 0;
  for (auto& a : answers) a = NO_ANSWER;
  memset(groupAnswer, NO_GROUP_ANSWER, sizeof(groupAnswer));
  orderLen = 0;
  windowEndsAt = 0;
  rosterClearScreen();  // latest activity wins: a restarted remote goes to the question
}

void quizStartCheck(uint32_t now) {
  beginQuestion(QuizKind::CONFIDENCE, CONFIDENCE_SET, 0);  // no timer
  history[0].stage = QuizStage::SETUP;
  // Not a quiz question: keeps the Q number as it is
  moveTo({QuizStage::OPEN, QuizPhase::OPEN, NO_CORRECT, cur.shownNo, 0}, now);
  Serial.println("quiz: confidence check started");
}

void quizStartPoll(uint8_t setIndex, uint32_t now) {
  beginQuestion(QuizKind::POLL, setIndex < NUM_ANSWER_SETS ? setIndex : DEFAULT_ANSWER_SET, 0);
  history[0].stage = QuizStage::SETUP;
  moveTo({QuizStage::OPEN, QuizPhase::OPEN, NO_CORRECT, cur.shownNo, 0}, now);
  Serial.printf("quiz: poll (%s) started\n", answerSet(set).name);
}

void quizLeaveCheck(uint32_t now) {
  bool check = kind == QuizKind::CONFIDENCE || kind == QuizKind::POLL;
  if (!check || cur.stage == QuizStage::SETUP) return;
  if (cur.stage == QuizStage::OPEN) quizClose(now);  // still answering: show them the results
  cur.stage = QuizStage::SETUP;  // the remotes keep the results until the next question
  historyLen = 0;
}

void quizStart(uint8_t type, bool groups, uint32_t now) {
  if (!elimAsking) elimOn = false;  // any other question ends an elimination game
  QuizKind k;
  if (type == TYPE_BUZZ) k = groups ? QuizKind::BUZZ_GROUP : QuizKind::BUZZ;
  else if (type == TYPE_PRIVATE) k = QuizKind::PRIVATE;
  else k = groups ? QuizKind::CHOICE_GROUP : QuizKind::CHOICE;
  beginQuestion(k, type < NUM_ANSWER_SETS ? type : DEFAULT_ANSWER_SET, timerSetting);

  uint16_t shown = cur.shownNo + 1;
  if (kind == QuizKind::PRIVATE) {
    goAt = now;  // straight to "press to answer": no "Get ready"
    moveTo({QuizStage::GO, QuizPhase::OPEN, NO_CORRECT, shown, 0}, now);
  } else if (isBuzz()) {
    moveTo({QuizStage::ARMED, QuizPhase::ARMED, NO_CORRECT, shown, 0}, now);
  } else {
    moveTo({QuizStage::OPEN, QuizPhase::OPEN, NO_CORRECT, shown, 0}, now);
  }
  Serial.printf("quiz: Q%u (%s%s) started\n", cur.shownNo, quizTypeName(type),
                isGroupChoice() ? ", groups" : "");
}

void quizStartWith(uint8_t id, uint32_t now) {
  if (id < 1 || id > MAX_REMOTES) return;
  // Start as "first to press", then give the turn straight to `id`
  quizStart(TYPE_PRIVATE, false, now);
  answers[id] = 0;  // counts as their press, so they can't queue again
  order[0] = {id, 0};
  orderLen = 1;
  QuizState next = cur;
  next.stage = QuizStage::TURN;
  next.phase = QuizPhase::TURN;
  moveTo(next, now);  // not in the history: undo goes back to before the question
  sendAck(id, true);  // tell its remote this is its go (so it can't press later)
  Serial.printf("quiz: private, remote %u answers\n", id);
}

bool quizLastWrong(uint8_t id) { return id >= 1 && id <= MAX_REMOTES && lastWrong[id]; }

void quizClose(uint32_t now) {
  if (cur.stage != QuizStage::OPEN) return;
  push();
  moveTo({QuizStage::CLOSED, QuizPhase::CLOSED, NO_CORRECT, cur.shownNo, 0}, now);
  Serial.printf("quiz: Q%u closed, %u answers\n", cur.shownNo, quizAnsweredCount());
}

void quizReveal(uint8_t correct, uint32_t now) {
  if (cur.stage != QuizStage::CLOSED) return;
  push();
  moveTo({QuizStage::REVEAL, QuizPhase::REVEAL, correct, cur.shownNo, 0}, now);
  Serial.printf("quiz: Q%u answer %s, %u right\n", cur.shownNo, answerSet(set).labels[correct],
                quizCountFor(correct));
}

void quizGo(uint32_t now) {
  if (cur.stage != QuizStage::ARMED) return;
  push();
  goAt = now;
  QuizState next = cur;
  next.stage = QuizStage::GO;
  next.phase = QuizPhase::OPEN;
  moveTo(next, now);
  Serial.printf("quiz: Q%u GO\n", cur.shownNo);
}

bool quizHasTurn() {
  return cur.stage == QuizStage::TURN && cur.turnIndex < orderLen && !windowOpen();
}

void quizRight(uint32_t now) {
  if (!quizHasTurn()) return;
  push();
  QuizState next = cur;
  next.stage = QuizStage::REVEAL;
  next.phase = QuizPhase::REVEAL;
  next.correct = order[cur.turnIndex].who;
  moveTo(next, now);
  Serial.printf("quiz: %u got it\n", cur.correct);
}

void quizWrong(uint32_t now) {
  if (!quizHasTurn()) return;
  push();
  QuizState next = cur;
  if (elimOn) {  // elimination: wrong is out, and the round is over
    next.stage = QuizStage::REVEAL;
    next.phase = QuizPhase::REVEAL;
    next.correct = NO_CORRECT;
    next.lastWho = order[cur.turnIndex].who;
    windowEndsAt = 0;
    moveTo(next, now);
    Serial.printf("quiz: %u is out\n", cur.lastWho);
    return;
  }
  next.turnIndex++;  // next fastest (or nobody yet: still open for presses)
  moveTo(next, now);
}

void quizEndRound(uint32_t now) {
  if (cur.stage != QuizStage::GO && cur.stage != QuizStage::TURN &&
      cur.stage != QuizStage::GUESSED)
    return;
  push();
  windowEndsAt = 0;
  QuizState next = cur;
  next.stage = QuizStage::REVEAL;
  next.phase = QuizPhase::REVEAL;
  next.correct = NO_CORRECT;  // nobody
  if (!isNumber()) next.lastWho = 0;  // elimination: nobody goes out
  moveTo(next, now);
}

// ---------- Number guess ----------

uint16_t quizNumberMax(uint8_t digits) {
  uint16_t m = 1;
  for (uint8_t i = 0; i < digits && i < 4; i++) m *= 10;
  return m - 1;
}

void quizStartNumber(uint8_t digits, uint16_t secret, uint32_t now) {
  if (digits < 1 || digits > 4) digits = 3;
  elimOn = false;  // a number guess ends an elimination game
  beginQuestion(QuizKind::NUMBER, DEFAULT_ANSWER_SET, 0);  // no timer: rounds have no fixed end
  numDigits = digits;
  numSecret = secret > quizNumberMax(digits) ? quizNumberMax(digits) : secret;
  QuizState next = {QuizStage::ARMED, QuizPhase::ARMED, NO_CORRECT, (uint16_t)(cur.shownNo + 1), 0};
  next.low = 0;
  next.high = quizNumberMax(digits);
  moveTo(next, now);
  Serial.printf("quiz: Q%u number guess, %u digits, secret %u\n", cur.shownNo, digits, numSecret);
}

// A guess from whoever has the turn
static void takeGuess(uint8_t id, uint16_t guess, uint32_t now) {
  if (!quizHasTurn() || order[cur.turnIndex].who != id) return;
  if (guess > quizNumberMax(numDigits)) return;
  push();
  QuizState next = cur;
  next.lastGuess = guess;
  next.lastWho = id;
  if (guess == numSecret) {
    next.lastResult = GUESS_RIGHT;
    next.stage = QuizStage::REVEAL;
    next.phase = QuizPhase::REVEAL;
    next.correct = id;  // +1 on the reveal
  } else {
    next.lastResult = guess < numSecret ? GUESS_HIGHER : GUESS_LOWER;
    if (guess < numSecret && guess + 1 > next.low) next.low = guess + 1;
    if (guess > numSecret && guess - 1 < next.high) next.high = guess - 1;
    next.stage = QuizStage::GUESSED;
    next.phase = QuizPhase::GUESSED;
  }
  moveTo(next, now);
  Serial.printf("quiz: remote %u guessed %u: %s\n", id, guess,
                next.lastResult == GUESS_RIGHT ? "right" :
                next.lastResult == GUESS_HIGHER ? "higher" : "lower");
}

void quizNextGuess(uint32_t now) {
  if (cur.stage != QuizStage::GUESSED) return;
  // A new round of presses: a new question number, so every remote starts
  // fresh (anyone can press again). The guesses so far are kept.
  QuizState keep = cur;
  qNo = newQuestionNo();
  step = 0;
  historyLen = 0;
  for (auto& a : answers) a = NO_ANSWER;
  orderLen = 0;
  windowEndsAt = 0;
  goAt = now;
  keep.stage = QuizStage::GO;
  keep.phase = QuizPhase::OPEN;
  keep.turnIndex = 0;
  keep.correct = NO_CORRECT;
  cur.phase = QuizPhase::NONE;  // so moveTo sends it
  moveTo(keep, now);
  Serial.println("quiz: number guess, next round");
}

uint8_t quizNumberDigits() { return numDigits; }
uint16_t quizNumberSecret() { return numSecret; }
uint16_t quizNumberLow() { return cur.low; }
uint16_t quizNumberHigh() { return cur.high; }
uint16_t quizNumberLastGuess() { return cur.lastGuess; }
uint8_t quizNumberLastWho() { return cur.lastWho; }
GuessResult quizNumberLastResult() { return (GuessResult)cur.lastResult; }

// ---------- Elimination ----------

void quizElimStart(uint32_t now) {
  elimOn = true;
  elimOver = false;
  elimNoneOut = false;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    inGame[id] = rosterInfo(id).state == RemoteState::ONLINE;
    hadGo[id] = false;
    outThisQ[id] = elimWinners[id] = false;
  }
  Serial.printf("quiz: elimination, %u in\n", elimLeft());
}

bool quizElimAsk(uint8_t how, uint32_t now) {
  if (!elimOn || elimOver) return false;
  elimAsking = true;
  bool ok = true;
  if (how < NUM_ANSWER_SETS) {
    quizStart(how, false, now);
  } else if (how == ELIM_FASTEST) {
    quizStart(TYPE_BUZZ, false, now);
  } else {
    // Random: someone still in (and here) who hasn't had a turn this time round
    uint8_t ids[MAX_REMOTES], n = 0;
    for (int pass = 0; pass < 2 && n == 0; pass++) {
      if (pass == 1)  // everyone's had a go: a new time round
        for (uint8_t id = 1; id <= MAX_REMOTES; id++) hadGo[id] = false;
      for (uint8_t id = 1; id <= MAX_REMOTES; id++)
        if (inGame[id] && !hadGo[id] && rosterInfo(id).state == RemoteState::ONLINE) ids[n++] = id;
    }
    if (n) {
      uint8_t id = ids[random(0, n)];
      hadGo[id] = true;
      quizStartWith(id, now);
    } else {
      ok = false;
    }
  }
  elimAsking = false;
  return ok;
}

void quizElimEnd(uint32_t now) {
  if (!elimOn || elimOver) return;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++)
    if (inGame[id]) scoreAdd(id, +1, rosterGroupOf(id));
  elimOver = true;
  historyLen = 0;  // not undoable
  pointsGiven = false;
  step++;
  sendQuestion(ID_ALL);
  rosterPingSoon(now);
  Serial.printf("quiz: elimination ended, %u win\n", elimLeft());
}

bool quizElimActive() { return elimOn && !elimOver; }
bool quizElimOver() { return elimOn && elimOver; }
bool quizElimIn(uint8_t id) { return id >= 1 && id <= MAX_REMOTES && inGame[id]; }
uint8_t quizElimLeft() { return elimLeft(); }
bool quizElimNoneOut() { return elimOn && elimNoneOut; }
uint8_t quizElimOutThisQuestion() {
  uint8_t n = 0;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) n += outThisQ[id];
  return n;
}

void quizNext(uint32_t now) {
  if (cur.stage != QuizStage::REVEAL) return;
  if (elimOn && elimOver) elimOn = false;  // the game is finished
  push();
  QuizState next = cur;
  next.stage = QuizStage::SETUP;  // remotes keep showing the reveal
  moveTo(next, now);
}

bool quizUndo(uint32_t now) {
  // Fastest finger: undo a "wrong" by giving the turn back; but if the turn
  // came straight from the presses (nobody marked wrong), skip to the next.
  if (quizHasTurn()) {
    bool undoWrong = historyLen && history[historyLen - 1].stage == QuizStage::TURN &&
                     history[historyLen - 1].turnIndex < cur.turnIndex;
    bool fromPresses = historyLen && history[historyLen - 1].stage == QuizStage::GO;
    if (!undoWrong && fromPresses) {
      QuizState next = cur;
      next.turnIndex++;
      moveTo(next, now);
      Serial.println("quiz: undo -> skipped to the next press");
      return true;
    }
  }
  if (historyLen == 0) return false;
  QuizState prev = history[--historyLen];
  if (prev.stage == QuizStage::ARMED) {
    // Back before GO: forget the presses (false starts stay out)
    for (auto& a : answers) {
      if (a != FALSE_START) a = NO_ANSWER;
    }
    orderLen = 0;
    windowEndsAt = 0;
  }
  moveTo(prev, now);
  Serial.printf("quiz: undo -> stage %u\n", (unsigned)cur.stage);
  return true;
}

void quizNewSeries(uint32_t now) {
  pointsGiven = false;  // nothing left to undo
  QuizState next = cur;
  next.stage = QuizStage::SETUP;
  next.shownNo = 0;
  if (cur.phase != QuizPhase::REVEAL && cur.phase != QuizPhase::NONE) {
    next.phase = QuizPhase::CANCELLED;  // remotes go back to "Get ready!"
    next.correct = NO_CORRECT;
  }
  windowEndsAt = 0;
  moveTo(next, now);
  historyLen = 0;
  Serial.println("quiz: new quiz, back to Q1");
}

// ---------- Fastest finger ----------

// Put e into order[], fastest first, but never ahead of position `from`
// (presses already ranked keep their place).
static void insertFrom(uint8_t from, BuzzEntry e) {
  uint8_t p = from;
  while (p < orderLen && order[p].ms <= e.ms) p++;
  memmove(order + p + 1, order + p, sizeof(BuzzEntry) * (orderLen - p));
  order[p] = e;
  orderLen++;
}

static void addPress(uint8_t id, uint16_t ms, uint32_t now) {
  uint8_t who = id;
  if (kind == QuizKind::BUZZ_GROUP) {
    who = rosterGroupOf(id);
    if (who == 0) return;  // not in a group
  }
  bool someoneAnswering = quizHasTurn();
  uint8_t from = someoneAnswering ? cur.turnIndex + 1 : cur.turnIndex;

  for (uint8_t i = 0; i < orderLen; i++) {
    if (order[i].who != who) continue;
    // Group already pressed: a faster member counts, if their place isn't taken yet
    if (i < from || ms >= order[i].ms) return;
    memmove(order + i, order + i + 1, sizeof(BuzzEntry) * (orderLen - i - 1));
    orderLen--;
    break;
  }
  if (orderLen >= MAX_REMOTES) return;
  insertFrom(from, {who, ms});

  if (someoneAnswering) {
    sendWanted = true;  // a later place in the queue: no hurry
  } else if (!windowOpen()) {
    windowEndsAt = now + BUZZ_WINDOW_MS;  // collect, then rank
    if (windowEndsAt == 0) windowEndsAt = 1;
  }
}

void quizSetTimer(uint8_t seconds) { timerSetting = seconds; }
uint8_t quizTimerSetting() { return timerSetting; }

uint32_t quizTimeLeftMs(uint32_t now) {
  if (!deadline) return 0;
  int32_t left = deadline - now;
  return left > 0 ? left : 0;
}

void quizUpdate(uint32_t now) {
  // Time's up (but if the first press is being collected, let it through)
  if (deadline && (int32_t)(now - deadline) >= 0 && !windowOpen()) {
    deadline = 0;
    Serial.println("quiz: time's up");
    if (cur.stage == QuizStage::OPEN) quizClose(now);
    else if (cur.stage == QuizStage::GO) quizEndRound(now);
  }
  if (windowOpen() && (int32_t)(now - windowEndsAt) >= 0) {
    windowEndsAt = 0;
    if (cur.stage == QuizStage::GO) {
      push();
      QuizState next = cur;
      next.stage = QuizStage::TURN;
      next.phase = QuizPhase::TURN;
      moveTo(next, now);
      if (quizHasTurn()) Serial.printf("quiz: first was %u (%u ms)\n", order[cur.turnIndex].who,
                                       order[cur.turnIndex].ms);
    } else {
      sendWanted = true;  // nobody was answering: the turn passes to the new press
    }
  }
  if (sendWanted && qNo && now - sentAt >= ORDER_SEND_MS) {
    step++;
    sendQuestion(ID_ALL);
  }
}

// ---------- Answers ----------

static void takeBuzz(uint8_t id, uint16_t value, uint32_t now) {
  if (answers[id] != NO_ANSWER) {  // already have it (or a false start): keep the first
    sendAck(id, true);
    return;
  }
  if (value == FALSE_START) {
    answers[id] = FALSE_START;
    Serial.printf("quiz: remote %u false start\n", id);
    sendAck(id, true);
    return;
  }
  bool open = cur.stage == QuizStage::GO || cur.stage == QuizStage::TURN;
  if (kind == QuizKind::PRIVATE && quizHasTurn()) open = false;  // someone is answering alone
  if (!open || value > MAX_BUZZ_MS) {
    sendAck(id, false);  // too late
    return;
  }
  answers[id] = value;
  addPress(id, value, now);
  Serial.printf("quiz: remote %u pressed (%u ms)\n", id, value);
  sendAck(id, true);
}

// Store an answer if answers are open. Always acknowledge, so the remote stops resending.
static void takeAnswer(uint8_t id, uint16_t answer, uint32_t now) {
  if (elimOn && !elimOver && !inGame[id] && kind != QuizKind::CONFIDENCE &&
      kind != QuizKind::POLL) {
    sendAck(id, false);  // out of the elimination game
    return;
  }
  if (isBuzz()) {
    takeBuzz(id, answer, now);
    return;
  }
  if (isGroupChoice()) {
    // The first member in answers for the group; the rest get the group's answer.
    uint8_t g = rosterGroupOf(id);
    if (g == 0) {
      sendAck(id, false);  // not in a group (its screen says so)
      return;
    }
    if (groupAnswer[g] == NO_GROUP_ANSWER && cur.phase == QuizPhase::OPEN &&
        answer < answerSet(set).count) {
      groupAnswer[g] = answer;
      sendWanted = true;  // tell the class, so teammates' remotes lock
      Serial.printf("quiz: remote %u answered %s for group %u\n", id, answerSet(set).labels[answer], g);
    }
    bool have = groupAnswer[g] != NO_GROUP_ANSWER;
    if (have) answers[id] = groupAnswer[g];
    sendAck(id, have);
    return;
  }
  bool have = answers[id] != NO_ANSWER;
  if (!have && cur.phase == QuizPhase::OPEN && answer < answerSet(set).count) {
    answers[id] = answer;
    Serial.printf("quiz: remote %u answered %s\n", id, answerSet(set).labels[answer]);
    have = true;
  }
  sendAck(id, have);  // a second answer is ignored: the first one locked in
}

bool quizHandle(const RadioPacket& p, uint32_t now) {
  if (p.hdr().type == MsgType::GUESS) {
    GuessMsg m;
    if (!p.as(m)) return true;
    uint8_t id = rosterIdForMac(p.mac);
    if (id == ID_NONE || id != m.hdr.remoteId || !isNumber()) return true;
    if (qNo == 0 || m.qNo != qNo || m.guessSeq != guessSeq) return true;  // old
    takeGuess(id, m.guess, now);
    return true;
  }
  if (p.hdr().type != MsgType::ANSWER) return false;
  AnswerMsg m;
  if (!p.as(m)) return true;
  uint8_t id = rosterIdForMac(p.mac);
  if (id == ID_NONE || id != m.hdr.remoteId) return true;  // not one of ours
  if (qNo == 0 || m.qNo != qNo) return true;               // an old question
  takeAnswer(id, m.answer, now);
  return true;
}

void quizOnPong(uint8_t id, const PongMsg& m, uint32_t now) {
  if (qNo == 0) return;
  if (m.qNo != qNo || m.qStep != step) {
    Serial.printf("roster: remote %u missed the question, resending\n", id);
    sendQuestion(id);
    // Restarted after locking in an answer: give it back
    if (m.qNo != qNo && answers[id] != NO_ANSWER) sendAck(id, true);
  }
  // Its ANSWER (or our ACK) was lost, but the PONG says what it locked in
  if (m.qNo == qNo && m.answer != NO_ANSWER && answers[id] != m.answer) takeAnswer(id, m.answer, now);
  // We have an answer for it that it doesn't know about (picked for a private
  // question, or our ACK was lost): tell it again
  if (m.qNo == qNo && m.answer == NO_ANSWER && answers[id] != NO_ANSWER) sendAck(id, true);
}

// ---------- Info ----------

QuizStage quizStage() { return cur.stage; }
QuizKind quizKind() { return kind; }
uint16_t quizShownNumber() { return cur.shownNo; }
uint8_t quizAnswerSet() { return set; }
uint8_t quizCorrect() { return cur.correct; }

uint16_t quizAnswerOf(uint8_t id) {
  if (id < 1 || id > MAX_REMOTES || !qNo) return NO_ANSWER;
  if (isGroupChoice()) {
    uint8_t g = rosterGroupOf(id);
    return (g && groupAnswer[g] != NO_GROUP_ANSWER) ? groupAnswer[g] : NO_ANSWER;
  }
  return answers[id];
}

bool quizGroupAnswered(uint8_t g) {
  return isGroupChoice() && g >= 1 && g <= MAX_GROUPS && groupAnswer[g] != NO_GROUP_ANSWER;
}

uint8_t quizAnsweredCount() {
  uint8_t n = 0;
  if (isGroupChoice()) {
    for (uint8_t g = 1; g <= MAX_GROUPS; g++) n += groupAnswer[g] != NO_GROUP_ANSWER;
    return qNo ? n : 0;
  }
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    n += answers[id] != NO_ANSWER && answers[id] != FALSE_START;
  }
  return qNo ? n : 0;
}

uint8_t quizCountFor(uint8_t option) {
  uint8_t n = 0;
  if (isGroupChoice()) {
    for (uint8_t g = 1; g <= MAX_GROUPS; g++) n += groupAnswer[g] == option;
    return qNo ? n : 0;
  }
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) n += answers[id] == option;
  return qNo ? n : 0;
}

uint8_t quizOrderLen() { return orderLen; }
uint8_t quizOrderWho(uint8_t i) { return i < orderLen ? order[i].who : 0; }
uint16_t quizOrderMs(uint8_t i) { return i < orderLen ? order[i].ms : 0; }
uint8_t quizTurnIndex() { return cur.turnIndex; }
