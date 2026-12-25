#include "master/roster.h"

#include <Arduino.h>

#include "common/groups.h"
#include "master/quiz.h"
#include "master/help.h"
#include "master/signin.h"
#include "master/lights.h"
#include "master/scores.h"

using namespace proto;

static constexpr uint32_t PING_EVERY_MS     = 3000;
static constexpr uint32_t OFFLINE_AFTER_MS  = 10000;  // about 3 missed pings
static constexpr uint32_t CONFIRM_PING_MS   = 300;    // quick ping after sending something
static constexpr uint32_t GROUPS_RESEND_MS  = 200;    // at most this often (one packet for all)
static constexpr uint32_t PICK_RESEND_MS    = 15000;  // resend a missed pick result for this long

struct Entry {
  bool used;
  bool online;
  uint8_t mac[6];
  uint32_t lastSeenMs;
  uint16_t lastPongSeq;      // which PING it last answered
  // what it last reported
  uint8_t r, g, b;
  uint8_t group;
  // what it should have
  uint8_t wantR, wantG, wantB;
  uint8_t wantGroup;
  bool inPick;               // was online for the current pick: resend the result if missed
};

static Entry table[MAX_REMOTES + 1] = {};  // index = remote ID; [0] unused
static uint8_t knownCount = 0;

static uint32_t nextPingAt = 0;
static uint16_t currentPingSeq = 0;
static uint8_t pingReplies = 0;      // answers to the ping still being counted
static uint8_t finishedReplies = 0;  // answers to the previous ping (shown on screen)

static uint8_t classR = 0, classG = 0, classB = 0;  // colour for remotes not in a group

static uint16_t screenCmdNo = 0;     // 0 = nothing sent yet
static ScreenId screenId = ScreenId::NONE;
static uint8_t screenParam = 0;

static uint16_t dealNo = 0;          // 0 = no groups dealt
static uint8_t numGroups = 0;
static bool groupsResendWanted = false;
static uint32_t groupsSentAt = 0;

static uint8_t wantFlags = 0;        // class-wide settings (FLAG_CALM ...)

static uint16_t pickNo = 0;          // 0 = no pick yet
static PickKind pickKind = PickKind::REMOTE;
static uint8_t pickValue = 0;
static uint32_t pickResultAt = 0;
static bool pickHasResult = false;

// Numbers for SET_SCREEN / GROUPS. They start at a random value each time the
// master boots, so a remote still holding a number from before a master reboot
// can't mistake a new send for one it has already obeyed. Never 0.
static uint16_t nextCommandNo() {
  static uint16_t n = 0;
  if (n == 0) n = (uint16_t)random(1, 60000);
  if (++n == 0) n = 1;
  return n;
}

static void printMac(const uint8_t m[6]) {
  Serial.printf("%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

static uint8_t findByMac(const uint8_t mac[6]) {
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    if (table[id].used && memcmp(table[id].mac, mac, 6) == 0) return id;
  }
  return ID_NONE;
}

// Give back the ID the remote asks for if it's free, else the lowest free ID.
static uint8_t pickId(uint8_t wanted) {
  if (wanted >= 1 && wanted <= MAX_REMOTES && !table[wanted].used) return wanted;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    if (!table[id].used) return id;
  }
  return ID_NONE;
}

// ---------- Sending ----------

static void sendAssignId(uint8_t id) {
  AssignIdMsg m = {};
  m.hdr.type = MsgType::ASSIGN_ID;
  m.hdr.remoteId = id;
  memcpy(m.mac, table[id].mac, 6);
  radioSend(nullptr, m);
}

static void sendColour(uint8_t to, uint8_t r, uint8_t g, uint8_t b) {
  SetColourMsg m = {};
  m.hdr.type = MsgType::SET_COLOUR;
  m.hdr.remoteId = to;
  m.r = r;
  m.g = g;
  m.b = b;
  radioSend(nullptr, m);
}

static void sendScreen(uint8_t to) {
  SetScreenMsg m = {};
  m.hdr.type = MsgType::SET_SCREEN;
  m.hdr.remoteId = to;
  m.cmdNo = screenCmdNo;
  m.screen = screenId;
  m.param = screenParam;
  radioSend(nullptr, m);
}

static void sendSettings(uint8_t to) {
  SettingsMsg m = {};
  m.hdr.type = MsgType::SETTINGS;
  m.hdr.remoteId = to;
  m.flags = wantFlags;
  radioSend(nullptr, m);
}

static void sendGroups(uint32_t now) {
  GroupsMsg m = {};
  m.hdr.type = MsgType::GROUPS;
  m.hdr.remoteId = ID_ALL;
  m.dealNo = dealNo;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    m.groupOf[id] = table[id].used ? table[id].wantGroup : 0;
  }
  radioSend(nullptr, m);
  groupsSentAt = now;
  groupsResendWanted = false;
}

// ---------- Groups ----------

// Only the group number: the remote shows the group colour on its LED itself,
// while its "My group" screen is open.
static void putInGroup(Entry& e, uint8_t g) { e.wantGroup = g; }

static uint8_t smallestGroup() {
  uint8_t size[MAX_GROUPS + 1] = {};
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    if (table[id].used && table[id].wantGroup) size[table[id].wantGroup]++;
  }
  uint8_t best = 1;
  for (uint8_t g = 2; g <= numGroups; g++) {
    if (size[g] < size[best]) best = g;
  }
  return best;
}

void rosterDeal(uint8_t n, uint32_t now) {
  if (n < 2) n = 2;
  if (n > MAX_GROUPS) n = MAX_GROUPS;

  // Online remotes in a random order (Fisher-Yates shuffle)
  uint8_t ids[MAX_REMOTES];
  uint8_t count = 0;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    if (table[id].used) table[id].wantGroup = 0;  // offline ones are placed when they return
    if (table[id].used && table[id].online) ids[count++] = id;
  }
  for (int i = count - 1; i > 0; i--) {
    int j = random(0, i + 1);
    uint8_t t = ids[i];
    ids[i] = ids[j];
    ids[j] = t;
  }

  // The groups in a random order too, so with fewer remotes than groups
  // (or one left over) it isn't always red that gets used first.
  uint8_t order[MAX_GROUPS];
  for (uint8_t g = 0; g < n; g++) order[g] = g + 1;
  for (int i = n - 1; i > 0; i--) {
    int j = random(0, i + 1);
    uint8_t t = order[i];
    order[i] = order[j];
    order[j] = t;
  }

  // Deal them out like cards, so group sizes differ by at most 1
  numGroups = n;
  dealNo = nextCommandNo();
  for (uint8_t i = 0; i < count; i++) putInGroup(table[ids[i]], order[i % n]);

  // The latest activity wins: a remote that restarts or joins late now goes
  // to its group, not to a screen sent before this deal.
  screenCmdNo = 0;

  sendGroups(now);
  nextPingAt = now + CONFIRM_PING_MS;
  Serial.printf("roster: dealt %u remotes into %u groups (deal %u)\n", count, n, dealNo);
}

uint8_t rosterDealtGroups() { return dealNo ? numGroups : 0; }

uint16_t rosterDealNo() { return dealNo; }

// ---------- Random picker ----------

static void sendPick(uint8_t to, PickPhase phase) {
  PickMsg m = {};
  m.hdr.type = MsgType::PICK;
  m.hdr.remoteId = to;
  m.pickNo = pickNo;
  m.phase = phase;
  m.kind = pickKind;
  m.value = pickValue;
  radioSend(nullptr, m);
}

void rosterPickSpin(uint32_t now) {
  pickNo = nextCommandNo();
  pickHasResult = false;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) table[id].inPick = table[id].used && table[id].online;
  sendPick(ID_ALL, PickPhase::SPIN);
}

void rosterPickResult(PickKind kind, uint8_t value, uint32_t now) {
  pickKind = kind;
  pickValue = value;
  pickHasResult = true;
  pickResultAt = now;
  sendPick(ID_ALL, PickPhase::RESULT);
  nextPingAt = now + CONFIRM_PING_MS;
  Serial.printf("roster: picked %s %u (pick %u)\n", kind == PickKind::GROUP ? "group" : "remote",
                value, pickNo);
}

uint8_t rosterGroupOf(uint8_t id) {
  return (id >= 1 && id <= MAX_REMOTES && table[id].used) ? table[id].wantGroup : 0;
}

// ---------- Receiving ----------

// Find the remote with this MAC, or add it. Returns ID_NONE if the list is full.
static uint8_t findOrAdd(const uint8_t mac[6], uint8_t wantedId, bool& isNew) {
  uint8_t id = findByMac(mac);
  isNew = (id == ID_NONE);
  if (!isNew) return id;

  id = pickId(wantedId);
  if (id == ID_NONE) {
    Serial.println("roster: full, remote ignored");
    return ID_NONE;
  }
  Entry& e = table[id];
  e = {};
  e.used = true;
  memcpy(e.mac, mac, 6);
  e.wantR = classR;
  e.wantG = classG;
  e.wantB = classB;
  knownCount++;
  return id;
}

static void markSeen(uint8_t id, uint32_t now) {
  Entry& e = table[id];
  e.lastSeenMs = now;
  if (!e.online) {
    e.online = true;
    Serial.printf("roster: remote %u online\n", id);
  }
}

static void handleHello(const RadioPacket& p, uint32_t now) {
  bool isNew;
  uint8_t id = findOrAdd(p.mac, p.hdr().remoteId, isNew);
  if (id == ID_NONE) return;
  markSeen(id, now);
  // Always answer, even a remote we know: its last ASSIGN_ID may have been lost.
  sendAssignId(id);
  Serial.printf("roster: HELLO from ");
  printMac(p.mac);
  Serial.printf(" -> ID %u (%s), %u known\n", id, isNew ? "new" : "known", knownCount);
}

static void handlePong(const RadioPacket& p, uint32_t now) {
  PongMsg m;
  if (!p.as(m)) return;

  bool isNew;
  uint8_t id = findOrAdd(p.mac, m.hdr.remoteId, isNew);
  if (id == ID_NONE) return;
  if (isNew || id != m.hdr.remoteId) {
    // We'd forgotten it (master rebooted) or it has the wrong ID: tell it.
    Serial.printf("roster: PONG from unlisted remote, now ID %u\n", id);
    sendAssignId(id);
  }

  Entry& e = table[id];
  markSeen(id, now);
  if (m.pingSeq == currentPingSeq && e.lastPongSeq != currentPingSeq) pingReplies++;
  e.lastPongSeq = m.pingSeq;
  e.r = m.r;
  e.g = m.g;
  e.b = m.b;
  e.group = (m.dealNo == dealNo) ? m.group : 0;

  // Settings first: "No flashing" matters most.
  if (m.flags != wantFlags) {
    Serial.printf("roster: remote %u has other settings, resending\n", id);
    sendSettings(id);
  }

  // The question before groups: a question in progress keeps the remote's screen.
  quizOnPong(id, m, now);
  scoresOnPong(id, m.scoresNo);
  lightsOnPong(id, m);
  helpOnPong(id, m, now);
  signinOnPong(id, m);

  // Groups next; colour and screen are checked again on the next PONG.
  if (dealNo) {
    if (e.wantGroup == 0) {
      putInGroup(e, smallestGroup());  // joined after the deal
      Serial.printf("roster: remote %u joined late, put in group %u\n", id, e.wantGroup);
    }
    if (m.dealNo != dealNo || m.group != e.wantGroup) {
      groupsResendWanted = true;
      return;  // colour is checked again on the next PONG
    }
  }

  if (e.r != e.wantR || e.g != e.wantG || e.b != e.wantB) {
    Serial.printf("roster: remote %u missed the colour, resending\n", id);
    sendColour(id, e.wantR, e.wantG, e.wantB);
  }

  if (screenCmdNo && m.screenCmdNo != screenCmdNo) {
    Serial.printf("roster: remote %u missed the screen, resending\n", id);
    sendScreen(id);
  }

  // A pick result is a moment, not an activity: only resend it for a while,
  // and only to remotes that were online when the pick started.
  if (pickHasResult && e.inPick && m.pickNo != pickNo && now - pickResultAt < PICK_RESEND_MS) {
    Serial.printf("roster: remote %u missed the pick, resending\n", id);
    sendPick(id, PickPhase::RESULT);
  }
}

bool rosterHandle(const RadioPacket& p, uint32_t now) {
  switch (p.hdr().type) {
    case MsgType::HELLO: handleHello(p, now); return true;
    case MsgType::PONG:  handlePong(p, now);  return true;
    default: return false;
  }
}

// ---------- Commands ----------

void rosterPingNow(uint32_t now) {
  PingMsg m = {};
  m.hdr.type = MsgType::PING;
  m.hdr.remoteId = ID_ALL;
  if (radioSend(nullptr, m)) {
    finishedReplies = pingReplies;  // previous ping has had its time to answer
    currentPingSeq = m.hdr.seq;     // radioSend filled it in
    pingReplies = 0;
  }
  nextPingAt = now + PING_EVERY_MS;
}

void rosterUpdate(uint32_t now) {
  if ((int32_t)(now - nextPingAt) >= 0) rosterPingNow(now);

  if (groupsResendWanted && now - groupsSentAt >= GROUPS_RESEND_MS) {
    Serial.println("roster: a remote missed its group, resending");
    sendGroups(now);
  }

  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    Entry& e = table[id];
    if (e.used && e.online && now - e.lastSeenMs > OFFLINE_AFTER_MS) {
      e.online = false;
      Serial.printf("roster: remote %u offline\n", id);
    }
  }
}

void rosterSetColour(uint8_t r, uint8_t g, uint8_t b, uint32_t now) {
  classR = r;
  classG = g;
  classB = b;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    table[id].wantR = r;
    table[id].wantG = g;
    table[id].wantB = b;
  }
  sendColour(ID_ALL, r, g, b);
  nextPingAt = now + CONFIRM_PING_MS;  // PONGs confirm it quickly and catch misses
}

void rosterSetFlags(uint8_t flags, uint32_t now) {
  wantFlags = flags;
  sendSettings(ID_ALL);
  nextPingAt = now + CONFIRM_PING_MS;
  Serial.printf("roster: settings 0x%02X sent to class\n", flags);
}

void rosterClassColour(uint8_t& r, uint8_t& g, uint8_t& b) {
  r = classR;
  g = classG;
  b = classB;
}

void rosterSendScreen(ScreenId screen, uint8_t param, uint32_t now) {
  screenCmdNo = nextCommandNo();
  screenId = screen;
  screenParam = param;
  sendScreen(ID_ALL);
  nextPingAt = now + CONFIRM_PING_MS;
  Serial.printf("roster: screen %u (param %u) sent to class\n", (unsigned)screen, param);
}

void rosterClearScreen() { screenCmdNo = 0; }

void rosterPingSoon(uint32_t now) { nextPingAt = now + CONFIRM_PING_MS; }

uint8_t rosterIdForMac(const uint8_t mac[6]) { return findByMac(mac); }

// ---------- Info ----------

RemoteInfo rosterInfo(uint8_t id) {
  if (id < 1 || id > MAX_REMOTES || !table[id].used) return {RemoteState::NONE, 0, 0, 0, 0};
  const Entry& e = table[id];
  return {e.online ? RemoteState::ONLINE : RemoteState::OFFLINE, e.r, e.g, e.b, e.group};
}

uint8_t rosterKnownCount() { return knownCount; }

uint8_t rosterOnlineCount() {
  uint8_t n = 0;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    if (table[id].used && table[id].online) n++;
  }
  return n;
}

uint8_t rosterLastPingReplies() { return finishedReplies; }
