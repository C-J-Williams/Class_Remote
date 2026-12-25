// Class Quiz - multiple-choice answer sets, shared by the master and the remotes.
// The question itself is on the teacher's board; the remotes only show the choices.
// To add a set: add a line below (at most 5 choices). Both boards must be flashed.

#pragma once
#include <stdint.h>

struct AnswerSet {
  const char* name;       // shown on the master ("A - D")
  uint8_t count;          // number of choices, 2..5
  const char* labels[5];  // shown on the remotes and the master's chart
  uint16_t colours[5];    // RGB565; the letter/word is always shown too (colour-blind friendly)
};

namespace qcol {
constexpr uint16_t RED = 0xF800, BLUE = 0x3DBF, YELLOW = 0xFFE0, GREEN = 0x07E0,
                   PURPLE = 0xA01F, CYAN = 0x07FF, ORANGE = 0xFC00;
}

static const AnswerSet ANSWER_SETS[] = {
    {"A - B", 2, {"A", "B"}, {qcol::RED, qcol::BLUE}},
    {"A - C", 3, {"A", "B", "C"}, {qcol::RED, qcol::BLUE, qcol::YELLOW}},
    {"A - D", 4, {"A", "B", "C", "D"}, {qcol::RED, qcol::BLUE, qcol::YELLOW, qcol::GREEN}},
    {"A - E", 5, {"A", "B", "C", "D", "E"},
     {qcol::RED, qcol::BLUE, qcol::YELLOW, qcol::GREEN, qcol::PURPLE}},
    {"Yes / No", 2, {"YES", "NO"}, {qcol::GREEN, qcol::RED}},
    {"True / False", 2, {"TRUE", "FALSE"}, {qcol::GREEN, qcol::RED}},
};
constexpr uint8_t NUM_ANSWER_SETS = sizeof(ANSWER_SETS) / sizeof(ANSWER_SETS[0]);
constexpr uint8_t DEFAULT_ANSWER_SET = 2;  // A - D

// Confidence check ("Check" on the master): not in the Quiz list.
// 1 = lost ... 5 = could teach it; the words go with the numbers.
constexpr uint8_t CONFIDENCE_SET = 0xC0;
static const AnswerSet CONFIDENCE = {
    "Confidence", 5, {"1", "2", "3", "4", "5"},
    {qcol::RED, qcol::ORANGE, qcol::YELLOW, 0x9FE0 /* light green */, qcol::GREEN}};
static const char* const CONFIDENCE_WORDS[5] = {"Lost", "Unsure", "Getting there", "Got it",
                                                "Could teach it"};

inline const AnswerSet& answerSet(uint8_t i) {
  if (i == CONFIDENCE_SET) return CONFIDENCE;
  return ANSWER_SETS[i < NUM_ANSWER_SETS ? i : 0];
}
