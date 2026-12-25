#include "remote/name_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "common/menu.h"
#include "common/radio.h"
#include "remote/class_state.h"
#include "remote/link.h"

using namespace proto;

static constexpr uint32_t RESEND_MS = 500;

// The list being received (pages) and the one we have in full
static uint16_t buildingNo = 0;
static uint8_t pagesGot = 0;
static uint8_t count = 0;
static char className[9] = "";
static char names[MAX_REMOTES][MAX_NAME_LEN + 1];
static uint8_t nameOf[MAX_REMOTES + 1];  // from CLAIMS

// Our claim waiting for the master: a name, or letting ours go
static bool pending = false;
static uint8_t pendingName = NO_NAME;
static uint32_t sentAt = 0;

static uint8_t selected = 0;
static bool needDraw = true;

static bool haveList() { return classState.namesNo != 0 && classState.namesNo == buildingNo; }
static uint8_t mine() {
  uint8_t id = linkId();
  return (haveList() && id >= 1 && id <= MAX_REMOTES) ? nameOf[id] : NO_NAME;
}
static bool takenByOther(uint8_t i) {
  for (uint8_t id = 1; id <= MAX_REMOTES; id++)
    if (id != linkId() && nameOf[id] == i) return true;
  return false;
}

const char* myName() {
  uint8_t n = mine();
  return n < count ? names[n] : nullptr;
}

const char* remoteLabel(uint8_t id) {
  if (haveList() && id >= 1 && id <= MAX_REMOTES && nameOf[id] < count) return names[nameOf[id]];
  static char bufs[4][8];
  static uint8_t next = 0;
  char* b = bufs[next++ % 4];
  snprintf(b, 8, "ID %u", id);
  return b;
}

static void sendClaim(uint32_t now) {
  ClaimMsg m = {};
  m.hdr.type = MsgType::CLAIM;
  m.hdr.remoteId = linkId();
  m.namesNo = classState.namesNo;
  m.name = pendingName;
  radioSend(linkMasterMac(), m);  // unicast; resent until CLAIMS shows it
  sentAt = now;
}

// Move the knob's choice to the next free name in direction dir (stays put if none)
static void moveSelection(int dir) {
  for (int k = 1; k <= count; k++) {
    int i = selected + dir * k;
    if (i < 0 || i >= count) return;  // stops at the ends, like the menu
    if (!takenByOther(i)) {
      selected = i;
      return;
    }
  }
}

static void firstFree() {
  if (selected < count && !takenByOther(selected)) return;
  for (uint8_t i = 0; i < count; i++)
    if (!takenByOther(i)) {
      selected = i;
      return;
    }
}

// ---------- Drawing ----------

static constexpr int LIST_Y = BODY_Y + 26, ROW_H = 30;
static constexpr uint8_t ROWS = 5;

static void drawList() {
  Adafruit_ST7789& tft = lcd();
  char buf[24];
  snprintf(buf, sizeof(buf), "Who are you? (%s)", className);
  displayTextInBox(0, BODY_Y + 2, SCREEN_W, 20, buf, ST77XX_WHITE, 2);
  uint8_t first = selected >= ROWS - 1 ? selected - (ROWS - 2) : 0;  // keep one below in view
  if (count > ROWS && first > count - ROWS) first = count - ROWS;
  if (count <= ROWS) first = 0;
  bool scrolls = count > ROWS;
  int rowX = 16, rowW = scrolls ? MENU_SCROLL_X - 4 - rowX : SCREEN_W - 32;
  for (uint8_t r = 0; r < ROWS && first + r < count; r++) {
    uint8_t i = first + r;
    int y = LIST_Y + r * ROW_H;
    bool sel = i == selected;
    bool taken = takenByOther(i);
    bool sending = pending && pendingName == i;
    uint16_t fg = taken ? COL_DARK_GREY : ST77XX_WHITE;
    if (sel) {
      tft.fillRoundRect(rowX, y, rowW, ROW_H - 2, 6, sending ? ST77XX_CYAN : ST77XX_YELLOW);
      fg = ST77XX_BLACK;
    }
    displayTextInBox(rowX, y, rowW, ROW_H - 2, names[i], fg, 3);
  }
  // The same arrows and position bar as the menu
  if (scrolls) menuDrawScroll(LIST_Y, LIST_Y + ROWS * ROW_H - 2, first, ROWS, count);
}

static void draw() {
  needDraw = false;
  lcd().fillRect(0, BODY_Y, SCREEN_W, BODY_END - BODY_Y, ST77XX_BLACK);
  if (!haveList() || count == 0) {
    displayTextInBox(0, BODY_Y + 30, SCREEN_W, 40, "No class yet", ST77XX_WHITE, 4);
    displayTextInBox(0, BODY_Y + 90, SCREEN_W, 24, "The teacher chooses it", COL_HINT, 2);
    displayFooter("Hold: menu");
    return;
  }
  const char* n = myName();
  if (n && !pending) {
    char buf[24];
    snprintf(buf, sizeof(buf), "Hi %s!", n);
    displayTextInBox(0, BODY_Y + 30, SCREEN_W, 50, buf, ST77XX_GREEN, inkWidth(buf, 4) <= SCREEN_W - 8 ? 4 : 3);
    displayTextInBox(0, BODY_Y + 100, SCREEN_W, 24, "Not you? Press arcade", COL_HINT, 2);
    displayFooter("Arcade: change  Hold: menu");
    return;
  }
  drawList();
  displayFooter(pending ? "Sending..." : "Turn: find you Arcade: me");
}

// ---------- Screen ----------

static void enter(uint32_t) {
  firstFree();
  needDraw = true;
}

static void event(const InputEvent& ev, uint32_t now) {
  if (!haveList() || count == 0 || (pending && pendingName != NO_NAME)) return;
  bool press = ev.type == EventType::ENC_CLICK ||
               (ev.type == EventType::BTN_PRESS && ev.button == BTN_ARCADE);
  if (myName() && !pending) {
    if (!press) return;
    // Wrong name: let it go and choose again
    selected = mine();
    pending = true;
    pendingName = NO_NAME;
    sendClaim(now);
  } else if (ev.type == EventType::ENC_RIGHT) {
    moveSelection(+1);
  } else if (ev.type == EventType::ENC_LEFT) {
    moveSelection(-1);
  } else if (press) {
    if (selected >= count || takenByOther(selected)) return;
    pending = true;
    pendingName = selected;
    sendClaim(now);
  } else {
    return;
  }
  needDraw = true;
}

static void update(uint32_t) {
  if (needDraw) draw();
}

// ---------- From the master ----------

void namesReceive(const NamesMsg& m, uint32_t now) {
  if (m.namesNo == classState.namesNo) return;  // a resend of the list we have
  if (m.namesNo != buildingNo) {                // a new class (or the same one again)
    buildingNo = m.namesNo;
    pagesGot = 0;
    count = m.count > MAX_REMOTES ? MAX_REMOTES : m.count;
    snprintf(className, sizeof(className), "%s", m.className);
    memset(nameOf, NO_NAME, sizeof(nameOf));
    pending = false;
    selected = 0;
  }
  uint8_t pages = count ? (count + NAMES_PER_PAGE - 1) / NAMES_PER_PAGE : 1;
  if (m.page >= pages) return;
  for (uint8_t i = 0; i < NAMES_PER_PAGE; i++) {
    uint8_t k = m.page * NAMES_PER_PAGE + i;
    if (k >= count) break;
    memcpy(names[k], m.names[i], MAX_NAME_LEN);
    names[k][MAX_NAME_LEN] = '\0';
  }
  pagesGot |= 1 << m.page;
  if (pagesGot != (1 << pages) - 1) return;  // more pages to come

  classState.namesNo = m.namesNo;  // all of it
  classState.claimsNo = 0;
  needDraw = true;
  Serial.printf("names: class %s, %u names\n", count ? className : "(none)", count);
  if (count) {
    firstFree();
    uiShow(&nameScreen, now);  // everyone picks their name
  } else if (uiCurrent() == &nameScreen) {
    needDraw = true;  // "No class yet"
  }
}

void claimsReceive(const ClaimsMsg& m, uint32_t now) {
  if (m.namesNo != classState.namesNo || m.claimsNo == classState.claimsNo) return;
  uint8_t before = mine();
  classState.claimsNo = m.claimsNo;
  memcpy(nameOf, m.nameOf, sizeof(nameOf));
  uint8_t now_ = mine();
  if (pending) {
    if (pendingName == NO_NAME && now_ == NO_NAME) pending = false;  // let go: done
    else if (pendingName != NO_NAME && now_ == pendingName) pending = false;  // ours now
    else if (pendingName != NO_NAME && takenByOther(pendingName)) pending = false;  // beaten to it
  } else if (before != NO_NAME && now_ == NO_NAME && count) {
    uiShow(&nameScreen, now);  // the teacher cleared it: choose again
  }
  firstFree();
  needDraw = true;
}

void namesTick(uint32_t now) {
  if (pending && now - sentAt >= RESEND_MS) sendClaim(now);
}

const Screen nameScreen = {"NAME", enter, event, update};
