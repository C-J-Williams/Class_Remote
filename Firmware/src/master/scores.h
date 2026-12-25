// Class Quiz - points for every remote and every colour group, kept on the
// master (in RAM: switching the master off clears them). Remotes get a copy
// (one SCORES packet for the class) so they can show the top 3 and their own
// points; a remote that restarts gets it again from its next PONG.
//
// Group points belong to the current groups: dealing new groups resets them.
// When a remote scores, its group scores too.

#pragma once
#include <stdint.h>

void scoreAdd(uint8_t id, int delta, uint8_t group);  // id 0 = group only; group 0 = none; never below 0
void scoresReset();                                   // everyone back to 0
uint16_t scoreOf(uint8_t id);
uint16_t groupScoreOf(uint8_t g);

void scoresUpdate(uint32_t now);                      // every loop(): sends changes
void scoresOnPong(uint8_t id, uint16_t theirScoresNo);  // resend if it's behind
