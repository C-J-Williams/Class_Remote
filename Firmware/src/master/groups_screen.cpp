#include "master/groups_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "common/groups.h"
#include "master/id_grid.h"
#include "master/roster.h"

static constexpr uint8_t MIN_GROUPS = 2;
static uint8_t choice = 4;           // groups to deal next
static char drawnLine[32];

static GridCell cellFor(uint8_t id) {
  RemoteInfo info = rosterInfo(id);
  uint16_t fill = ST77XX_BLACK;
  if (info.state == RemoteState::ONLINE && info.group) {
    const GroupInfo& g = groupInfo(info.group);
    fill = gridColour(g.r, g.g, g.b);
  }
  return {info.state, fill};
}

static void drawLine() {
  char line[32];
  uint8_t dealt = rosterDealtGroups();
  const char* state = dealt == 0 ? "not dealt" : (dealt == choice ? "dealt" : "press deal");
  snprintf(line, sizeof(line), "< %u groups >  %-10s", choice, state);  // padded: wipes old text
  if (strcmp(line, drawnLine) == 0) return;
  strcpy(drawnLine, line);
  displayText(8, BODY_Y + 8, line, ST77XX_WHITE, 2);
}

static void enter(uint32_t) {
  gridReset();
  drawnLine[0] = '\0';
  displayFooter("Arcade: deal  4: wait");
}

static void event(const InputEvent& ev, uint32_t now) {
  const uint8_t range = proto::MAX_GROUPS - MIN_GROUPS + 1;
  switch (ev.type) {
    case EventType::ENC_RIGHT:
      choice = MIN_GROUPS + (choice - MIN_GROUPS + 1) % range;
      break;
    case EventType::ENC_LEFT:
      choice = MIN_GROUPS + (choice - MIN_GROUPS + range - 1) % range;
      break;
    case EventType::ENC_CLICK:
      rosterDeal(choice, now);
      break;
    case EventType::BTN_PRESS:
      if (ev.button == BTN_ARCADE) rosterDeal(choice, now);
      break;
    default:
      break;
  }
}

static void update(uint32_t) {
  drawLine();
  gridUpdate(cellFor);
}

const Screen groupsScreen = {"GROUPS", enter, event, update};
