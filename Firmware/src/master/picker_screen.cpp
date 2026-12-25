#include "master/picker_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "common/groups.h"
#include "master/id_grid.h"
#include "master/roster.h"
#include "master/signin.h"

using proto::MAX_GROUPS;
using proto::MAX_REMOTES;
using proto::PickKind;

// Roulette: a step every FIRST_STEP_MS, each step a bit slower, until LAST_STEP_MS.
static constexpr uint32_t FIRST_STEP_MS = 50;
static constexpr uint32_t LAST_STEP_MS  = 350;
static constexpr float    SLOW_DOWN     = 1.12f;

enum class Option : uint8_t { REMOTE, GROUP, RESET };
static Option option = Option::REMOTE;

// Fair turns: who has been picked since the last start-over
static bool usedRemote[MAX_REMOTES + 1];
static bool usedGroup[MAX_GROUPS + 1];
static uint16_t groupsPoolDeal = 0;  // the deal usedGroup belongs to

enum class State : uint8_t { CHOOSING, SPINNING, LANDED, RESET_DONE };
static State state = State::CHOOSING;
static PickKind spinKind = PickKind::REMOTE;
static uint8_t highlight = 0;        // remote ID or group number lit right now
static uint8_t winner = 0;
static uint8_t candidates[MAX_REMOTES];
static uint8_t numCandidates = 0;
static uint32_t nextStepAt = 0;
static uint32_t stepMs = FIRST_STEP_MS;

static char drawnLine[32];

static bool online(uint8_t id) { return rosterInfo(id).state == RemoteState::ONLINE; }

static bool groupHasOnline(uint8_t g) {
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    if (online(id) && rosterGroupOf(id) == g) return true;
  }
  return false;
}

static void syncGroupPool() {
  if (rosterDealNo() != groupsPoolDeal) {  // new deal: everyone gets a fresh turn
    groupsPoolDeal = rosterDealNo();
    memset(usedGroup, 0, sizeof(usedGroup));
  }
}

// Fill `candidates` with who can be picked now. If everyone has had a turn,
// start over. Returns how many.
static uint8_t findCandidates(PickKind kind) {
  for (int pass = 0; pass < 2; pass++) {
    numCandidates = 0;
    if (kind == PickKind::REMOTE) {
      for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
        if (online(id) && !usedRemote[id]) candidates[numCandidates++] = id;
      }
    } else {
      syncGroupPool();
      for (uint8_t g = 1; g <= rosterDealtGroups(); g++) {
        if (groupHasOnline(g) && !usedGroup[g]) candidates[numCandidates++] = g;
      }
    }
    if (numCandidates > 0 || pass == 1) break;
    // everyone has had a turn: start over
    if (kind == PickKind::REMOTE) memset(usedRemote, 0, sizeof(usedRemote));
    else memset(usedGroup, 0, sizeof(usedGroup));
  }
  return numCandidates;
}

static void resetTurns() {
  memset(usedRemote, 0, sizeof(usedRemote));
  memset(usedGroup, 0, sizeof(usedGroup));
}

static const char* optionName(Option o) {
  switch (o) {
    case Option::REMOTE: return "Remote";
    case Option::GROUP:  return "Group";
    default:             return "Reset turns";
  }
}

static void nextOption(int dir) {
  // Group is only offered once groups have been dealt
  const Option all[3] = {Option::REMOTE, Option::GROUP, Option::RESET};
  int i = (int)option;
  do {
    i = (i + dir + 3) % 3;
  } while (all[i] == Option::GROUP && rosterDealtGroups() == 0);
  option = all[i];
  state = State::CHOOSING;
}

// ---------- Drawing ----------

static GridCell cellFor(uint8_t id) {
  RemoteInfo info = rosterInfo(id);
  if (info.state != RemoteState::ONLINE) return {info.state, ST77XX_BLACK};

  bool spinOrLanded = state == State::SPINNING || state == State::LANDED;
  if (spinOrLanded && spinKind == PickKind::GROUP) {
    uint8_t g = rosterGroupOf(id);
    if (g && g == highlight) {
      const GroupInfo& gi = groupInfo(g);
      return {info.state, gridColour(gi.r, gi.g, gi.b)};
    }
    syncGroupPool();
    if (g && usedGroup[g]) return {info.state, COL_DARK_GREY};  // its group has had a turn
    return {info.state, ST77XX_BLACK};
  }
  if (spinOrLanded && id == highlight) {
    return {info.state, state == State::LANDED ? (uint16_t)ST77XX_YELLOW : (uint16_t)ST77XX_WHITE};
  }
  if (option == Option::REMOTE && usedRemote[id]) return {info.state, COL_DARK_GREY};  // had a turn
  if (option == Option::GROUP) {  // its group has had a turn
    syncGroupPool();
    uint8_t g = rosterGroupOf(id);
    if (g && usedGroup[g]) return {info.state, COL_DARK_GREY};
  }
  return {info.state, ST77XX_BLACK};
}

static void drawLine() {
  char text[32];
  switch (state) {
    case State::SPINNING:
      snprintf(text, sizeof(text), "Picking...");
      break;
    case State::LANDED:
      if (spinKind == PickKind::GROUP) snprintf(text, sizeof(text), "Picked: %s", groupInfo(winner).name);
      else snprintf(text, sizeof(text), "Picked: %s", signinLabel(winner));
      break;
    case State::RESET_DONE:
      snprintf(text, sizeof(text), "Turns reset");
      break;
    default:
      if (option == Option::RESET) {
        snprintf(text, sizeof(text), "< %s >", optionName(option));
      } else {
        PickKind k = option == Option::GROUP ? PickKind::GROUP : PickKind::REMOTE;
        snprintf(text, sizeof(text), "< %s >  %u left", optionName(option), findCandidates(k));
      }
      break;
  }
  char line[32];
  snprintf(line, sizeof(line), "%-26s", text);  // padded: wipes old text
  if (strcmp(line, drawnLine) == 0) return;
  strcpy(drawnLine, line);
  uint16_t colour = state == State::LANDED ? ST77XX_YELLOW : ST77XX_WHITE;
  displayText(8, BODY_Y + 8, line, colour, 2);
}

// ---------- Screen ----------

static void startPick(uint32_t now) {
  spinKind = option == Option::GROUP ? PickKind::GROUP : PickKind::REMOTE;
  if (findCandidates(spinKind) == 0) return;  // nobody online
  winner = candidates[random(0, numCandidates)];
  highlight = candidates[random(0, numCandidates)];
  stepMs = FIRST_STEP_MS;
  nextStepAt = now + stepMs;
  state = State::SPINNING;
  rosterPickSpin(now);
}

static void stepRoulette(uint32_t now) {
  if ((int32_t)(now - nextStepAt) < 0) return;
  stepMs = (uint32_t)(stepMs * SLOW_DOWN);
  if (stepMs >= LAST_STEP_MS) {
    // land on the winner
    highlight = winner;
    state = State::LANDED;
    if (spinKind == PickKind::GROUP) usedGroup[winner] = true;
    else usedRemote[winner] = true;
    rosterPickResult(spinKind, winner, now);
    return;
  }
  if (numCandidates > 1) {  // jump somewhere new
    uint8_t next;
    do next = candidates[random(0, numCandidates)]; while (next == highlight);
    highlight = next;
  }
  nextStepAt = now + stepMs;
}

static void enter(uint32_t) {
  if (state != State::SPINNING) state = State::CHOOSING;
  if (option == Option::GROUP && rosterDealtGroups() == 0) option = Option::REMOTE;
  gridReset();
  drawnLine[0] = '\0';
  // BTN 1 (class to "Get ready!") still works; there's no room to say so
  displayFooter("Arcade:pick 3:reset 4:wait");
}

static void event(const InputEvent& ev, uint32_t now) {
  if (state == State::SPINNING) return;  // let it land
  switch (ev.type) {
    case EventType::ENC_RIGHT: nextOption(+1); break;
    case EventType::ENC_LEFT:  nextOption(-1); break;
    case EventType::ENC_CLICK:
    case EventType::BTN_PRESS:
      if (ev.type == EventType::BTN_PRESS && ev.button == BTN_3) {  // quick reset
        resetTurns();
        state = State::RESET_DONE;
        break;
      }
      if (ev.type == EventType::BTN_PRESS && ev.button != BTN_ARCADE) return;
      if (option == Option::RESET) {
        resetTurns();
        state = State::RESET_DONE;
      } else {
        startPick(now);
      }
      break;
    default: break;
  }
}

static void update(uint32_t now) {
  if (state == State::SPINNING) stepRoulette(now);
  drawLine();
  gridUpdate(cellFor);
}

const Screen pickerScreen = {"PICKER", enter, event, update};
