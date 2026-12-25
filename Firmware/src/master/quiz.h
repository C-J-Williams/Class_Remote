// Class Quiz - the master's side of a question: what stage it is at, who
// answered what, and undo. The Quiz screen (quiz_screen.cpp) drives it.
//
// Multiple choice:
//   SETUP -> OPEN -> CLOSED -> REVEAL -> SETUP (next question) ...
//   choose   students  teacher    remotes show right / wrong
//   type     answer    picks the  (+1 to everyone right)
//                      right one
//
// Group challenge: multiple choice, one answer per colour group. The first
// member to lock in answers for the group; the others' remotes then show it.
// Counts, the chart and the points (+1 per group right) are by group.
//
// Private / follow-up: one student answers alone. Either the first to press
// (like Fastest without "Get ready"), or one the teacher picks (on the grid,
// or at random from those who got the last multiple-choice question wrong).
// Nobody else can press while they answer; marked wrong, it opens up to
// "Anyone else?".
//
// Fastest finger (each remote, or fastest group: first press per group):
//   SETUP -> ARMED -> GO -> TURN -> REVEAL -> SETUP ...
//            "Get     "GO!"  fastest    "ID 5 got it!" (+1)
//            ready"          answers;   or nobody
//            (early          right: REVEAL, wrong: the next fastest's turn
//            press =
//            out)
//   Presses are ranked by each remote's own time from GO, collected for
//   250 ms after the first one arrives, so radio retries can't change the order.
//
// Answer timer (quizSetTimer, for the next questions): counts down while
// answers are open (multiple choice) or until the first press (Fastest,
// Private). At 0 answers close by themselves, or the round ends with nobody.
// Once someone has the turn there's no timer. Undo reopens with a fresh one.
//
// Undo (quizUndo) steps back one stage at a time, and from SETUP back to the
// last REVEAL. In a TURN it gives the turn back to the person marked wrong, or,
// if the turn came straight from GO (an accidental press), skips to the next.
// Each question has its own history: starting a new one clears it.
//
// Answers are kept in RAM on the master only. A remote that restarts keeps
// its place: its PONG shows it has an old question, so it gets the current one
// again, and an answer it locked in is still on the master.

#pragma once
#include <stdint.h>
#include "common/protocol.h"
#include "common/quiz_sets.h"
#include "common/radio.h"

enum class QuizStage : uint8_t { SETUP, OPEN, CLOSED, REVEAL, ARMED, GO, TURN, GUESSED };

// Question types for quizStart: the answer sets, then fastest finger.
// Each can be for everyone or for groups (quizStart's `groups`).
constexpr uint8_t TYPE_BUZZ       = NUM_ANSWER_SETS;
constexpr uint8_t TYPE_PRIVATE    = NUM_ANSWER_SETS + 1;  // first to press (quizStart)
constexpr uint8_t TYPE_NUMBER     = NUM_ANSWER_SETS + 2;  // number guess (quizStartNumber)
constexpr uint8_t TYPE_ELIM       = NUM_ANSWER_SETS + 3;  // elimination game (quizElimStart)
constexpr uint8_t NUM_QUIZ_TYPES  = NUM_ANSWER_SETS + 4;

// Elimination: a game of questions where a wrong answer is out. Each question
// is asked one of these ways (quizElimAsk): an answer set (multiple choice:
// wrong or no answer = out, but if everyone still in is wrong nobody goes out),
// fastest (1 right = still in, 2 wrong = out) or random (someone still in who
// hasn't had a turn this time round; 1 / 2 the same). Outs happen on the
// reveal, so undo puts them back. No points per question: the last one left
// gets +1 (or everyone still in, if the teacher ends it: quizElimEnd).
constexpr uint8_t ELIM_FASTEST    = NUM_ANSWER_SETS;
constexpr uint8_t ELIM_RANDOM     = NUM_ANSWER_SETS + 1;
constexpr uint8_t NUM_ELIM_TYPES  = NUM_ANSWER_SETS + 2;
void quizElimStart(uint32_t now);                  // everyone online is in
bool quizElimAsk(uint8_t how, uint32_t now);       // false: nobody to ask
void quizElimEnd(uint32_t now);                    // everyone still in wins
bool quizElimActive();                             // a game is on (not over)
bool quizElimOver();                               // won: showing the winner(s)
bool quizElimIn(uint8_t id);
uint8_t quizElimLeft();
bool quizElimNoneOut();                            // this reveal: everyone wrong, nobody out
uint8_t quizElimOutThisQuestion();                 // how many went out on this reveal
const char* quizTypeName(uint8_t type);

// groups: one answer per group (group challenge / fastest group). Only once groups are dealt.
void quizStart(uint8_t type, bool groups, uint32_t now);  // SETUP -> OPEN (choice) or ARMED (buzz)
void quizStartWith(uint8_t id, uint32_t now);     // private: remote `id` answers (TURN)
bool quizLastWrong(uint8_t id);                   // got the last multiple choice wrong
// Confidence check (the "Check" screen): 1-5, anonymous, no points, no
// timer, not numbered. OPEN -> (quizClose) CLOSED = results on every remote.
void quizStartCheck(uint32_t now);
void quizStartPoll(uint8_t answerSet, uint32_t now);  // a vote: same, with any answer set
void quizLeaveCheck(uint32_t now);  // done with it: closes it if open (the remotes
                                    // keep the results), the master back to SETUP
void quizClose(uint32_t now);                     // choice: OPEN -> CLOSED
void quizReveal(uint8_t correct, uint32_t now);   // choice: CLOSED -> REVEAL
void quizGo(uint32_t now);                        // buzz: ARMED -> GO
void quizRight(uint32_t now);                     // buzz: whoever's turn it is got it (+1)
void quizWrong(uint32_t now);                     // buzz: next fastest's turn
void quizEndRound(uint32_t now);                  // buzz: GO/TURN -> REVEAL, nobody got it

// Number guess: the teacher sets a secret with `digits` digits. Each round is
// fastest finger; whoever has the turn dials a guess and the master shows
// everyone higher / lower (GUESSED) and narrows the range. Arcade then starts
// the next round (quizNextGuess). Right = +1 and REVEAL. quizWrong skips the
// one guessing; quizEndRound shows the number (nobody got it).
void quizStartNumber(uint8_t digits, uint16_t secret, uint32_t now);  // -> ARMED
void quizNextGuess(uint32_t now);                 // GUESSED -> GO (a new round of presses)
uint16_t quizNumberMax(uint8_t digits);           // 9, 99, 999, 9999
uint8_t quizNumberDigits();
uint16_t quizNumberSecret();
uint16_t quizNumberLow();
uint16_t quizNumberHigh();
uint16_t quizNumberLastGuess();
uint8_t quizNumberLastWho();                      // 0 = no guess yet
proto::GuessResult quizNumberLastResult();
void quizNext(uint32_t now);                      // REVEAL -> SETUP (remotes keep the reveal)
bool quizUndo(uint32_t now);                      // back one stage; false if nothing to undo
// Start a new quiz: numbering goes back to Q1 and undo history is cleared.
// A question still in progress is cancelled. (Scores are reset separately.)
void quizNewSeries(uint32_t now);
void quizUpdate(uint32_t now);                    // every loop(): timers, fastest-finger timing
void quizSetTimer(uint8_t seconds);               // 0 = off; used from the next question
uint8_t quizTimerSetting();
uint32_t quizTimeLeftMs(uint32_t now);            // 0 = no timer running

QuizStage quizStage();
proto::QuizKind quizKind();
uint16_t quizShownNumber();          // "Q3": questions asked since the master started
uint8_t quizAnswerSet();
uint8_t quizCorrect();               // choice: the right answer; buzz: who got it (NO_CORRECT)
uint16_t quizAnswerOf(uint8_t id);   // proto::NO_ANSWER = none (group challenge: its group's)
uint8_t quizAnsweredCount();         // choice: answers; groups: groups in; buzz: presses
uint8_t quizCountFor(uint8_t option);  // choice: remotes (or groups) that chose it
bool quizGroupAnswered(uint8_t g);   // group challenge

// Fastest finger: who pressed, fastest first (remote IDs, or groups)
uint8_t quizOrderLen();
uint8_t quizOrderWho(uint8_t i);
uint16_t quizOrderMs(uint8_t i);
uint8_t quizTurnIndex();
bool quizHasTurn();                  // someone is answering now (order[turnIndex])

// From loop(): an ANSWER from a remote. True if it was one.
bool quizHandle(const RadioPacket& p, uint32_t now);
// From the roster, on every PONG: resend what the remote missed.
void quizOnPong(uint8_t id, const proto::PongMsg& m, uint32_t now);
