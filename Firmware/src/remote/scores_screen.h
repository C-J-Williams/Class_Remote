// Class Quiz - the remote's "Scores" screen: a top 3 podium (remote IDs, or
// group colours in group mode) and this remote's own points underneath.
// The master's Scores screen sends the class here; students can also open
// it from the menu (group view if they're in a group).

#pragma once
#include <stdint.h>
#include "common/protocol.h"
#include "common/ui.h"

extern const Screen scoresScreen;

void scoresReceive(const proto::ScoresMsg& m);  // SCORES from the master
void scoresShowGroups(bool groups);             // next time the screen opens (master's choice)
uint16_t myScore();                             // 0 until scores arrive
uint16_t myGroupScore();                        // our group's points (0 if not in one)
