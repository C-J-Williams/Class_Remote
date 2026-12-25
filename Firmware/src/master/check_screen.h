// Class Quiz - master's "Check" screen: everything that isn't scored.
// Anonymous: the master only ever shows how many chose each option, never who
// chose what. No points, no timer, and they don't count as quiz questions.
//
//   Confidence  students rate themselves 1-5 (1 Lost, 2 Unsure, 3 Getting
//               there, 4 Got it, 5 Could teach it). Shows the class average.
//   Poll        a vote with any answer set (2: which set): A-B ... A-E,
//               Yes/No, True/False.
//
//   Turn     Confidence / Poll (before asking)
//   Arcade   ask the class / close and show the results (on every remote too)
//            / ask again
//   3        undo (reopen, or cancel)

#pragma once
#include "common/ui.h"

extern const Screen checkScreen;
