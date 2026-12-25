// Class Quiz - master's "Quiz" screen.
//
//   SETUP   Turn: question type (A-B ... A-E, Yes/No, True/False, Fastest).
//           2: Everyone / Groups (once groups are dealt): group challenge, or
//           fastest group. Arcade: ask. Every remote goes to its quiz screen.
//
// Multiple choice
//   OPEN    The grid fills in cyan as students lock in. Arcade: close answers.
//   CLOSED  Bar chart of the answers. Turn to the right answer, Arcade: reveal.
//   REVEAL  Remotes show right / wrong. Turn: chart <-> grid (green = right,
//           red = wrong). Arcade: next question.
//
// Fastest finger / fastest group
//   ARMED   Read the question. Remotes say "Get ready" (pressing now = out).
//           Arcade: GO!
//   GO      Waiting for the first press. Arcade: end the round (nobody).
//   TURN    The presses, fastest first. 1: right (+1)  2: wrong (next one's
//           turn)  Arcade: end the round.
//   REVEAL  Who got it. Arcade: next question.
//
//   3       Undo, at any stage (see master/quiz.h).

#pragma once
#include "common/ui.h"

extern const Screen quizScreen;
