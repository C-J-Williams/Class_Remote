// Class Quiz - the remote's answer screen (multiple choice).
//
// A new question from the master brings every remote here.
// Multiple choice: turn the knob to choose, press the arcade button (or click)
// to lock the answer in. It is resent until the master says "got it"; then it
// can't be changed. On the reveal: a green "Correct!" screen (LED green), or
// the right answer.
// Fastest finger: "Get ready..." (pressing now = out for this round), then a
// green "GO!": press! The remote times its own press from GO. The fastest gets
// a yellow "Your turn!" screen (LED yellow; in fastest group, the screen and
// LED are the group's colour); the rest see who's answering and
// their place in line.
// Nothing flashes, so it is the same with "No flashing" on.

#pragma once
#include <stdint.h>
#include "common/protocol.h"
#include "common/ui.h"

extern const Screen quizScreen;
// The confidence check (1-5) uses the same code with the title CHECK. After
// it closes it shows "Thanks!" and the class's (anonymous) chart.
extern const Screen checkScreen;
extern const Screen pollScreen;  // a vote (any answer set): the same, titled POLL

void quizQuestion(const proto::QuestionMsg& m, uint32_t now);  // QUESTION from the master
void quizAck(const proto::AnswerAckMsg& m);                     // ANSWER_ACK from the master
void quizTick(uint32_t now);  // every loop(): resends an answer the master hasn't confirmed
bool quizInProgress();        // a question is open or closed (not yet revealed)
bool quizLed(uint8_t& r, uint8_t& g, uint8_t& b);  // green while showing "Correct!"
