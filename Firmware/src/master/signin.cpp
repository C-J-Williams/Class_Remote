#include "master/signin.h"

#include <Arduino.h>

#include "master/classes.h"
#include "master/roster.h"

using namespace proto;

static constexpr uint32_t PAGE_GAP_MS = 25;    // between the pages of one list
static constexpr uint32_t LIST_GAP_MS = 1000;  // resend the whole list at most this often
static constexpr uint32_t CLAIMS_GAP_MS = 150;

// A copy of the class as it was sent: editing the lists mid-lesson changes nothing
static int activeClass = -1;
static char activeName[9] = "";
static char names[MAX_REMOTES][MAX_NAME_LEN + 1];
static uint8_t count = 0;

static uint8_t nameOf[MAX_REMOTES + 1];  // per remote ID (NO_NAME = none)
static uint16_t namesNo = 0, claimsNo = 0;

static bool listWanted = true, claimsWanted = true;
static uint8_t nextPage = 0;       // sending a list: the next page
static uint32_t pageAt = 0, listAt = 0, claimsAt = 0;

static uint16_t nextNo(uint16_t& n) {
  if (n == 0) n = (uint16_t)random(1, 60000);  // random start: see nextCommandNo() in roster
  if (++n == 0) n = 1;
  return n;
}

static uint8_t pages() { return count ? (count + NAMES_PER_PAGE - 1) / NAMES_PER_PAGE : 1; }

static void claimsChanged() {
  static uint16_t n = 0;
  claimsNo = nextNo(n);
  claimsWanted = true;
}

void signinSetClass(int c, uint32_t now) {
  static uint16_t n = 0;
  activeClass = (c >= 0 && c < NUM_CLASSES && classSize(c)) ? c : -1;
  count = 0;
  activeName[0] = '\0';
  if (activeClass >= 0) {
    snprintf(activeName, sizeof(activeName), "%s", className(c));
    count = classSize(c) > MAX_REMOTES ? MAX_REMOTES : classSize(c);
    for (uint8_t i = 0; i < count; i++) snprintf(names[i], sizeof(names[i]), "%s", studentName(c, i));
  }
  memset(nameOf, NO_NAME, sizeof(nameOf));
  namesNo = nextNo(n);
  listWanted = true;
  nextPage = 0;
  listAt = 0;
  claimsChanged();
  Serial.printf("signin: class %s (%u names) sent\n", activeClass >= 0 ? activeName : "(none)", count);
}

int signinClass() { return activeClass; }
const char* signinClassName() { return activeName; }
uint8_t signinCount() { return count; }

uint8_t signinSignedIn() {
  uint8_t n = 0;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) n += nameOf[id] != NO_NAME;
  return n;
}

const char* signinNameOf(uint8_t id) {
  if (id < 1 || id > MAX_REMOTES || nameOf[id] >= count) return nullptr;
  return names[nameOf[id]];
}

const char* signinLabel(uint8_t id) {
  const char* n = signinNameOf(id);
  if (n) return n;
  static char bufs[4][8];
  static uint8_t next = 0;
  char* b = bufs[next++ % 4];
  snprintf(b, 8, "ID %u", id);
  return b;
}

bool signinNamesInUse() { return activeClass >= 0 && count > 0; }

static void sendPage(uint8_t page) {
  NamesMsg m = {};
  m.hdr.type = MsgType::NAMES;
  m.hdr.remoteId = ID_ALL;
  m.namesNo = namesNo;
  m.count = count;
  m.page = page;
  snprintf(m.className, sizeof(m.className), "%s", activeName);
  for (uint8_t i = 0; i < NAMES_PER_PAGE; i++) {
    uint8_t k = page * NAMES_PER_PAGE + i;
    if (k < count) memcpy(m.names[i], names[k], sizeof(m.names[i]));
  }
  radioSend(nullptr, m);
}

static void sendClaims() {
  ClaimsMsg m = {};
  m.hdr.type = MsgType::CLAIMS;
  m.hdr.remoteId = ID_ALL;
  m.namesNo = namesNo;
  m.claimsNo = claimsNo;
  memcpy(m.nameOf, nameOf, sizeof(m.nameOf));
  radioSend(nullptr, m);
}

void signinUpdate(uint32_t now) {
  if (namesNo == 0) signinSetClass(-1, now);  // first run: no class
  // The list, a page at a time; then the claims
  if (listWanted && now - listAt >= LIST_GAP_MS && now - pageAt >= PAGE_GAP_MS) {
    sendPage(nextPage++);
    pageAt = now;
    if (nextPage >= pages()) {
      nextPage = 0;
      listWanted = false;
      listAt = now;
      claimsWanted = true;  // right after the list
    }
    return;
  }
  if (claimsWanted && !listWanted && now - claimsAt >= CLAIMS_GAP_MS && now - pageAt >= PAGE_GAP_MS) {
    sendClaims();
    claimsAt = now;
    claimsWanted = false;
  }
}

bool signinHandle(const RadioPacket& p, uint32_t) {
  if (p.hdr().type != MsgType::CLAIM) return false;
  ClaimMsg m;
  if (!p.as(m)) return true;
  uint8_t id = rosterIdForMac(p.mac);
  if (id == ID_NONE || id != m.hdr.remoteId || id > MAX_REMOTES) return true;
  if (m.namesNo != namesNo) {
    listWanted = true;  // it has an old list
    return true;
  }
  if (m.name == NO_NAME) {
    if (nameOf[id] != NO_NAME) {
      Serial.printf("signin: remote %u let go of %s\n", id, names[nameOf[id]]);
      nameOf[id] = NO_NAME;
      claimsChanged();
    } else {
      claimsWanted = true;
    }
    return true;
  }
  if (m.name >= count) return true;
  for (uint8_t other = 1; other <= MAX_REMOTES; other++) {
    if (other != id && nameOf[other] == m.name) {  // taken: tell it so
      claimsWanted = true;
      return true;
    }
  }
  if (nameOf[id] != m.name) {
    nameOf[id] = m.name;
    claimsChanged();
    Serial.printf("signin: remote %u is %s (%u/%u)\n", id, names[m.name], signinSignedIn(), count);
  } else {
    claimsWanted = true;  // it hasn't seen it yet
  }
  return true;
}

void signinOnPong(uint8_t id, const PongMsg& m) {
  if (!namesNo) return;
  if (m.namesNo != namesNo) listWanted = true;  // missed the list (or restarted)
  else if (m.claimsNo != claimsNo) claimsWanted = true;
}
