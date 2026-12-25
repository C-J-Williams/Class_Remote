// Class Quiz - kids' remote firmware (arcade button, knob, LCD, LED; no buttons 1-4)
//
// Works on its own (menu + dice) and, in the background, stays joined to the
// master: answers pings, shows the colour the master sends on its LED, goes to
// the screen the master sends the class to, and shows its colour group.
// Students can always leave a sent screen by holding the knob (menu).
// Title bar status:  "ID 3" green = master heard recently
//                    "ID 3" orange = had a master, not heard for 10 s
//                    "No master" grey = not joined yet

#include <Arduino.h>

#include "common/dice.h"
#include "common/display.h"
#include "common/groups.h"
#include "common/input.h"
#include "common/led.h"
#include "common/menu.h"
#include "common/radio.h"
#include "common/settings.h"
#include "common/ui.h"
#include "remote/class_state.h"
#include "remote/group_screen.h"
#include "remote/help_screen.h"
#include "remote/link.h"
#include "remote/name_screen.h"
#include "remote/pick_screen.h"
#include "remote/quiz_screen.h"
#include "remote/scores_screen.h"
#include "remote/traffic_screen.h"
#include "remote/wait_screen.h"

// ---- The kids' menu: add new screens here ----
static const MenuItem MENU[] = {
    {"Quiz", &quizScreen},
    {"Scores", &scoresScreen},
    {"Dice", &diceScreen},
    {"My group", &groupScreen},
    {"Traffic light", &trafficScreen},
    {"Help", &helpScreen},
    {"My name", &nameScreen},
};

// Screen off after this long with no knob or button (saves battery). Anything
// from the master that changes what's on screen wakes it too.
static constexpr uint32_t SCREEN_OFF_MS = 3UL * 60 * 1000;

ClassState classState = {0, 0, 0, 0, 0, 0, 0, 0, 0, proto::NO_ANSWER, 0, 0, proto::LIGHT_NONE,
                          0, 0, 0, 0, 0};

// The class colour is the LED's normal colour; updateLed() decides what shows.
static void handleSetColour(const RadioPacket& p) {
  proto::SetColourMsg m;
  if (!p.as(m)) return;
  classState.r = m.r;
  classState.g = m.g;
  classState.b = m.b;
  Serial.printf("colour: %u,%u,%u\n", m.r, m.g, m.b);
}

// "Send to class": obey each cmdNo once, so a student who then leaves the
// screen through the menu isn't pulled back by the master's resends.
static void handleSetScreen(const RadioPacket& p, uint32_t now) {
  proto::SetScreenMsg m;
  if (!p.as(m) || m.cmdNo == classState.screenCmdNo) return;
  classState.screenCmdNo = m.cmdNo;
  switch (m.screen) {
    case proto::ScreenId::DICE:
      diceSetType(m.param);
      uiShow(&diceScreen, now);
      break;
    case proto::ScreenId::PICKER:
      pickReady();
      uiShow(&pickScreen, now);
      break;
    case proto::ScreenId::WAITING:
      uiShow(&waitScreen, now);
      break;
    case proto::ScreenId::SCORES:
      scoresShowGroups(m.param == 1);
      uiShow(&scoresScreen, now);
      break;
    case proto::ScreenId::TRAFFIC:
      uiShow(&trafficScreen, now);
      break;
    case proto::ScreenId::MENU:
      uiShow(&menuScreen, now);
      break;
    case proto::ScreenId::HELP:
      uiShow(&helpScreen, now);
      break;
    default:
      break;
  }
  Serial.printf("class: master sent screen %u (param %u)\n", (unsigned)m.screen, m.param);
}

// Colour groups: one packet lists every remote's group.
static void handleGroups(const RadioPacket& p, uint32_t now) {
  proto::GroupsMsg m;
  uint8_t id = linkId();
  if (!p.as(m) || id == proto::ID_NONE || id > proto::MAX_REMOTES) return;
  uint8_t g = m.groupOf[id];
  bool newDeal = m.dealNo != classState.dealNo;
  if (!newDeal && g == classState.group) return;  // a resend we already have

  classState.dealNo = m.dealNo;
  classState.group = g;
  Serial.printf("class: group %u (%s)\n", g, groupInfo(g).name);
  // A question in progress keeps the screen; the group shows in the title bar.
  if (newDeal && g && !quizInProgress()) uiShow(&groupScreen, now);
}

// Class-wide settings from the master; saved in flash so they hold after a restart.
static void handleSettings(const RadioPacket& p) {
  proto::SettingsMsg m;
  if (!p.as(m)) return;
  bool calm = m.flags & proto::FLAG_CALM;
  if (calm != calmMode()) Serial.printf("settings: No flashing %s\n", calm ? "ON" : "OFF");
  setCalmMode(calm);
}

// Random picker: SPIN shows "Picking...", RESULT says who was picked.
static uint16_t lastSpinNo = 0;
static void handlePick(const RadioPacket& p, uint32_t now) {
  proto::PickMsg m;
  if (!p.as(m)) return;

  if (m.phase == proto::PickPhase::SPIN) {
    if (m.pickNo == lastSpinNo || m.pickNo == classState.pickNo) return;  // seen it
    lastSpinNo = m.pickNo;
    pickSpin(now);
    uiShow(&pickScreen, now);
    return;
  }

  if (m.pickNo == classState.pickNo) return;  // a resend we already have
  classState.pickNo = m.pickNo;
  bool me = (m.kind == proto::PickKind::REMOTE) ? (m.value == linkId())
                                                : (m.value != 0 && m.value == classState.group);
  pickResult(m.kind, m.value, me, now);
  if (uiCurrent() != &pickScreen) uiShow(&pickScreen, now);
  Serial.printf("pick: %s %u%s\n", m.kind == proto::PickKind::GROUP ? "group" : "remote", m.value,
                me ? " - that's me!" : "");
}

// The ONLY place that sets the LED. In order of priority:
//   a pick (rainbow / picked flash), dice rolling (dim fade), the teacher is
//   coming for help (white glow), "Correct!" (green),
//   the group colour while on the "My group" screen, our traffic light (dim,
//   until the teacher clears it), otherwise the class colour from the master
//   (often off).
static void updateLed(uint32_t now) {
  uint8_t r, g, b;
  if (!pickLed(now, r, g, b) && !diceLed(now, r, g, b) && !helpLed(now, r, g, b) &&
      !quizLed(r, g, b)) {
    if (uiCurrent() == &groupScreen && classState.group) {
      const GroupInfo& gi = groupInfo(classState.group);
      r = gi.r; g = gi.g; b = gi.b;
    } else if (trafficLed(r, g, b)) {
      // our traffic light, gently, until the teacher clears it
    } else {
      r = classState.r; g = classState.g; b = classState.b;
    }
  }
  uint8_t cr, cg, cb;
  ledGet(cr, cg, cb);
  if (r != cr || g != cg || b != cb) ledSet(r, g, b);
}

// Title bar: "GROUP 2" on its colour (if in a group), then the ID.
static void updateStatus(uint32_t now) {
  if (!linkHasMaster()) {
    displaySetStatus("No master", COL_HINT);
    return;
  }
  char text[16];
  const char* name = myName();  // our name once we've picked it, else our ID
  if (name) snprintf(text, sizeof(text), "%s", name);
  else snprintf(text, sizeof(text), "ID %u", linkId());
  uint16_t colour = linkMasterHeard(now) ? ST77XX_GREEN : ST77XX_ORANGE;

  if (classState.group) {
    const GroupInfo& gi = groupInfo(classState.group);
    char badge[12];
    // With a name there's only room for a short badge
    snprintf(badge, sizeof(badge), name ? "G%u" : "GROUP %u", classState.group);
    displaySetStatus(text, colour, badge, lcd().color565(gi.r, gi.g, gi.b));
  } else {
    displaySetStatus(text, colour);
  }
}

void setup() {
  ledBegin();  // first, so the LED doesn't flash on at boot
  Serial.begin(115200);
  Serial.println("\n=== Class Quiz REMOTE ===");
  settingsBegin();  // "No flashing" etc. from flash, before anything lights up
  inputBegin();
  displayBegin();
  linkBegin();

  menuSetItems(MENU, sizeof(MENU) / sizeof(MENU[0]));
  uiSetScreenTimeout(SCREEN_OFF_MS);
  uiBegin(&menuScreen, &menuScreen, millis());
}

void loop() {
  uint32_t now = millis();

  inputUpdate(now);
  InputEvent ev;
  while (inputNext(ev)) {
    if (uiInputActive(now)) uiEvent(ev, now);  // the first input only wakes the screen
  }

  RadioPacket pkt;
  while (radioReceive(pkt)) {
    if (linkHandle(pkt, now)) continue;
    if (!linkIsForMe(pkt)) continue;
    uiWake(now);  // the master sent something for us: show it

    switch (pkt.hdr().type) {
      case proto::MsgType::SET_COLOUR: handleSetColour(pkt); break;
      case proto::MsgType::SET_SCREEN: handleSetScreen(pkt, now); break;
      case proto::MsgType::GROUPS:     handleGroups(pkt, now); break;
      case proto::MsgType::PICK:       handlePick(pkt, now); break;
      case proto::MsgType::SETTINGS:   handleSettings(pkt); break;
      case proto::MsgType::QUESTION: {
        proto::QuestionMsg m;
        if (pkt.as(m)) quizQuestion(m, now);
        break;
      }
      case proto::MsgType::SCORES: {
        proto::ScoresMsg m;
        if (pkt.as(m)) scoresReceive(m);
        break;
      }
      case proto::MsgType::NAMES: {
        proto::NamesMsg m;
        if (pkt.as(m)) namesReceive(m, now);
        break;
      }
      case proto::MsgType::CLAIMS: {
        proto::ClaimsMsg m;
        if (pkt.as(m)) claimsReceive(m, now);
        break;
      }
      case proto::MsgType::HELP_QUEUE: {
        proto::HelpQueueMsg m;
        if (pkt.as(m)) helpQueueReceive(m);
        break;
      }
      case proto::MsgType::HELP_DONE: {
        proto::HelpDoneMsg m;
        if (pkt.as(m)) helpDoneReceive(m, now);
        break;
      }
      case proto::MsgType::LIGHTS: {
        proto::LightsMsg m;
        if (pkt.as(m)) lightsReceive(m);
        break;
      }
      case proto::MsgType::ANSWER_ACK: {
        proto::AnswerAckMsg m;
        if (pkt.as(m)) quizAck(m);
        break;
      }
      default: break;
    }
  }

  linkUpdate(now);
  quizTick(now);
  namesTick(now);
  updateStatus(now);
  uiUpdate(now);
  updateLed(now);
}
