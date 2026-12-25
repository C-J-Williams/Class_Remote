#include "master/help.h"

#include <Arduino.h>

#include "master/roster.h"

using namespace proto;

static constexpr uint32_t SEND_GAP_MS = 200;
static constexpr uint8_t UNDO_DEPTH = 8;

static uint8_t queue[MAX_REMOTES];
static uint8_t len = 0;
static uint8_t req[MAX_REMOTES + 1];        // the request each queued remote is waiting with
static uint32_t joinedAt[MAX_REMOTES + 1];
static uint8_t servedReq[MAX_REMOTES + 1];  // last request answered (0 = none)
static bool restored[MAX_REMOTES + 1];      // put back by undo: its remote may not know yet

struct Served { uint8_t id, req, place; uint32_t joinedAt; };
static Served undoStack[UNDO_DEPTH];
static uint8_t undoLen = 0;

static uint16_t queueNo = 0;
static uint16_t changeNo = 1;
static bool sendWanted = true;
static uint32_t sentAt = 0;

static void changed() {
  static uint16_t n = 0;
  if (n == 0) n = (uint16_t)random(1, 60000);  // random start: see nextCommandNo() in roster
  if (++n == 0) n = 1;
  queueNo = n;
  changeNo++;
  sendWanted = true;
}

static int placeOf(uint8_t id) {
  for (uint8_t i = 0; i < len; i++)
    if (queue[i] == id) return i;
  return -1;
}

static void removeAt(uint8_t place) {
  memmove(&queue[place], &queue[place + 1], len - place - 1);
  len--;
}

static void insertAt(uint8_t place, uint8_t id) {
  if (len >= MAX_REMOTES) return;
  if (place > len) place = len;
  memmove(&queue[place + 1], &queue[place], len - place);
  queue[place] = id;
  len++;
}

static void sendDone(uint8_t id, uint8_t r, bool coming) {
  HelpDoneMsg m = {};
  m.hdr.type = MsgType::HELP_DONE;
  m.hdr.remoteId = id;
  m.req = r;
  m.coming = coming ? 1 : 0;
  radioSend(nullptr, m);
}

static void join(uint8_t id, uint8_t r, uint32_t now) {
  if (id < 1 || id > MAX_REMOTES || r == 0) return;
  restored[id] = false;
  if (servedReq[id] == r) {  // already answered: it missed "on my way"
    sendDone(id, r, true);
    return;
  }
  int p = placeOf(id);
  req[id] = r;
  if (p >= 0) return;  // already waiting
  joinedAt[id] = now;
  insertAt(len, id);
  changed();
  Serial.printf("help: remote %u asked (%u waiting)\n", id, len);
}

static void leave(uint8_t id) {
  int p = placeOf(id);
  if (p < 0) return;
  removeAt(p);
  changed();
  Serial.printf("help: remote %u left the queue\n", id);
}

uint8_t helpLen() { return len; }
uint8_t helpIdAt(uint8_t place) { return place < len ? queue[place] : 0; }
uint32_t helpWaitMs(uint8_t place, uint32_t now) {
  return place < len ? now - joinedAt[queue[place]] : 0;
}
uint16_t helpChangeNo() { return changeNo; }

void helpServe(uint8_t place, uint32_t now) {
  if (place >= len) return;
  uint8_t id = queue[place];
  if (undoLen == UNDO_DEPTH) {  // keep the newest
    memmove(&undoStack[0], &undoStack[1], sizeof(Served) * (UNDO_DEPTH - 1));
    undoLen--;
  }
  undoStack[undoLen++] = {id, req[id], place, joinedAt[id]};
  servedReq[id] = req[id];
  restored[id] = false;
  removeAt(place);
  changed();
  sendDone(id, req[id], true);
  Serial.printf("help: on my way to remote %u\n", id);
}

bool helpUndo(uint32_t now) {
  if (undoLen == 0) return false;
  Served s = undoStack[--undoLen];
  if (placeOf(s.id) < 0) insertAt(s.place, s.id);
  req[s.id] = s.req;
  joinedAt[s.id] = s.joinedAt;
  servedReq[s.id] = 0;
  restored[s.id] = true;
  changed();
  sendDone(s.id, s.req, false);
  Serial.printf("help: undo, remote %u back in line\n", s.id);
  return true;
}

void helpUpdate(uint32_t now) {
  if (queueNo == 0) changed();
  if (!sendWanted || now - sentAt < SEND_GAP_MS) return;
  HelpQueueMsg m = {};
  m.hdr.type = MsgType::HELP_QUEUE;
  m.hdr.remoteId = ID_ALL;
  m.queueNo = queueNo;
  m.len = len;
  memcpy(m.ids, queue, len);
  radioSend(nullptr, m);
  sentAt = now;
  sendWanted = false;
}

bool helpHandle(const RadioPacket& p, uint32_t now) {
  if (p.hdr().type != MsgType::HELP) return false;
  HelpMsg m;
  if (!p.as(m)) return true;
  uint8_t id = rosterIdForMac(p.mac);
  if (id == ID_NONE || id != m.hdr.remoteId) return true;
  if (m.want) join(id, m.req, now);
  else leave(id);
  return true;
}

void helpOnPong(uint8_t id, const PongMsg& m, uint32_t now) {
  if (id < 1 || id > MAX_REMOTES) return;
  if (m.helpWant) {
    join(id, m.helpReq, now);
  } else if (placeOf(id) >= 0) {
    if (restored[id]) sendDone(id, req[id], false);  // undone: tell it again
    else leave(id);                                   // it left and we missed it
  }
  if (queueNo && m.helpQueueNo != queueNo) sendWanted = true;
}
