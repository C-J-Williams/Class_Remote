// Class Quiz - the master's list of remotes, and what each one should be showing.
//
// Joining: a remote broadcasts HELLO; the master gives it an ID (1..MAX_REMOTES)
// and broadcasts ASSIGN_ID with the remote's MAC. The same MAC always gets the
// same ID while the master is running.
//
// Online: the master broadcasts PING every 3 s. A remote that hasn't answered
// for 10 s shows as offline (it keeps its ID). If the master reboots, the
// remotes' PONGs put them straight back on the list with their old IDs.
//
// Keeping remotes in step: broadcasts have no acknowledge, so every PONG says
// what the remote has (LED colour, last screen sent, group). Anything that
// doesn't match what the master wants is sent again to that remote.
//
//   rosterSetColour   every remote's LED to one colour
//   rosterSendScreen  every remote to one screen ("send to class"). Each send
//                     is obeyed once, so students can leave it via the menu.
//                     Remotes that join later get it too.
//   rosterDeal        shuffle the online remotes into colour groups. Remotes
//                     that join later go into the smallest group. A deal
//                     replaces any screen sent before it (latest wins).
//                     Only the group number is sent: each remote shows its
//                     group colour on its LED while its "My group" screen is
//                     open, so the master doesn't force the LED colour.
//   rosterPickSpin/Result  the random picker (see below).
//
// Kept in RAM only.

#pragma once
#include <stdint.h>
#include "common/protocol.h"
#include "common/radio.h"

enum class RemoteState : uint8_t { NONE, OFFLINE, ONLINE };

struct RemoteInfo {
  RemoteState state;
  uint8_t r, g, b;  // colour the remote last reported
  uint8_t group;    // group the remote last reported (0 = none)
};

bool rosterHandle(const RadioPacket& p, uint32_t now);  // true if it was HELLO or PONG
void rosterUpdate(uint32_t now);    // call every loop(): pings, offline timeouts, resends
void rosterPingNow(uint32_t now);

void rosterSetColour(uint8_t r, uint8_t g, uint8_t b, uint32_t now);
void rosterClassColour(uint8_t& r, uint8_t& g, uint8_t& b);  // the last one set

// Class-wide settings (proto::FLAG_CALM ...): sent to every remote, and resent
// to any remote whose PONG reports different flags (including ones that join later).
void rosterSetFlags(uint8_t flags, uint32_t now);
void rosterSendScreen(proto::ScreenId screen, uint8_t param, uint32_t now);
void rosterDeal(uint8_t numGroups, uint32_t now);
uint8_t rosterDealtGroups();        // groups in the current deal, 0 = none dealt
uint16_t rosterDealNo();            // changes with every deal (0 = none)
uint8_t rosterGroupOf(uint8_t id);  // group the master put remote `id` in (0 = none)

// Random picker: SPIN tells every online remote to show "Picking...", then
// RESULT tells them who was picked. Missed results are resent for 15 s.
void rosterPickSpin(uint32_t now);
void rosterPickResult(proto::PickKind kind, uint8_t value, uint32_t now);

// A question started: forget the last "send to class" screen, so a remote that
// restarts goes to the question, not to that screen (latest activity wins).
void rosterClearScreen();
void rosterPingSoon(uint32_t now);  // ping in 0.3 s, to confirm something just sent
uint8_t rosterIdForMac(const uint8_t mac[6]);  // ID_NONE if not on the list

RemoteInfo rosterInfo(uint8_t id);
uint8_t rosterKnownCount();         // remotes with an ID
uint8_t rosterOnlineCount();
uint8_t rosterLastPingReplies();    // how many answered the last finished PING
