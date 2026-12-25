#include "master/scores.h"

#include <Arduino.h>

#include "common/protocol.h"
#include "common/radio.h"
#include "master/roster.h"

using namespace proto;

static constexpr uint32_t SEND_GAP_MS = 200;  // at most this often (one packet for all)

static uint16_t remoteScore[MAX_REMOTES + 1];
static uint16_t groupScore[MAX_GROUPS + 1];
static uint16_t scoresNo = 0;  // 0 until the first send
static bool sendWanted = true;
static uint32_t sentAt = 0;
static uint16_t dealSeen = 0;

static void changed() {
  static uint16_t n = 0;
  if (n == 0) n = (uint16_t)random(1, 60000);  // random start: see nextCommandNo() in roster
  if (++n == 0) n = 1;
  scoresNo = n;
  sendWanted = true;
}

static void add(uint16_t& score, int delta) {
  int v = (int)score + delta;
  score = v < 0 ? 0 : (v > 60000 ? 60000 : v);
}

void scoreAdd(uint8_t id, int delta, uint8_t group) {
  if (id >= 1 && id <= MAX_REMOTES) add(remoteScore[id], delta);  // id 0: the group only
  if (group >= 1 && group <= MAX_GROUPS) add(groupScore[group], delta);
  changed();
}

void scoresReset() {
  memset(remoteScore, 0, sizeof(remoteScore));
  memset(groupScore, 0, sizeof(groupScore));
  changed();
  Serial.println("scores: reset");
}

uint16_t scoreOf(uint8_t id) { return (id >= 1 && id <= MAX_REMOTES) ? remoteScore[id] : 0; }
uint16_t groupScoreOf(uint8_t g) { return (g >= 1 && g <= MAX_GROUPS) ? groupScore[g] : 0; }

static void send(uint32_t now) {
  ScoresMsg m = {};
  m.hdr.type = MsgType::SCORES;
  m.hdr.remoteId = ID_ALL;
  m.scoresNo = scoresNo;
  memcpy(m.remote, remoteScore, sizeof(m.remote));
  memcpy(m.group, groupScore, sizeof(m.group));
  radioSend(nullptr, m);
  sentAt = now;
  sendWanted = false;
}

void scoresUpdate(uint32_t now) {
  if (scoresNo == 0) changed();
  if (rosterDealNo() != dealSeen) {  // new groups: their points start again
    dealSeen = rosterDealNo();
    memset(groupScore, 0, sizeof(groupScore));
    changed();
  }
  if (sendWanted && now - sentAt >= SEND_GAP_MS) send(now);
}

void scoresOnPong(uint8_t, uint16_t theirScoresNo) {
  if (scoresNo && theirScoresNo != scoresNo) sendWanted = true;
}
