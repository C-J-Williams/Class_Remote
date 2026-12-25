#include "common/dice.h"

#include <Arduino.h>

#include "common/display.h"
#include "common/settings.h"

struct DiceType {
  const char* name;
  int lo, hi;
  uint8_t count;  // how many dice roll together (1-3)
  bool dots;      // show dot patterns instead of numbers (only for 1-6)
};

// To add a dice, add a line here. The knob steps through them in this order.
// No total is shown on purpose: the students add the dice up themselves.
static const DiceType DICE[] = {
    {"D6", 1, 6, 1, false},
    {"2 x D6", 1, 6, 2, false},
    {"3 x D6", 1, 6, 3, false},
    {"D6 dots", 1, 6, 1, true},
    {"2 x D6 dots", 1, 6, 2, true},
    {"3 x D6 dots", 1, 6, 3, true},
    {"0-9", 0, 9, 1, false},
    {"2 x 0-9", 0, 9, 2, false},
    {"3 x 0-9", 0, 9, 3, false},
    {"1-10", 1, 10, 1, false},
    {"D20", 1, 20, 1, false},
    {"D100", 1, 100, 1, false},
};
static constexpr uint8_t NUM_DICE = sizeof(DICE) / sizeof(DICE[0]);

// Colours of the 1st, 2nd and 3rd dice.
static constexpr uint8_t MAX_COUNT = 3;
static const uint16_t DIE_COLOURS[MAX_COUNT] = {ST77XX_RED, 0x3DBF /* light blue */, ST77XX_YELLOW};

static constexpr uint32_t ROLL_MS    = 700;  // how long the dice flicker
static constexpr uint32_t FLICKER_MS = 60;   // new random faces this often while rolling
static constexpr uint8_t  LED_LEVEL  = 40;   // LED peak brightness while rolling (0-255): a gentle fade

// Layout: the dice name, then a row of rounded boxes centred in the space below.
static constexpr int NAME_Y     = BODY_Y + 12;
static constexpr int RESULT_TOP = 80;

struct BoxSize {
  int w, h, radius;
  uint8_t textSize;  // size 10 = 60x80 px per character, size 8 = 48x64
};
static constexpr BoxSize ONE_NUMBER = {216, 120, 14, 10};  // wide enough for "100"
static constexpr BoxSize ONE_DOTS   = {120, 120, 14, 10};  // square, like a real dice
static constexpr BoxSize SEVERAL    = {84, 84, 10, 8};
static constexpr int BOX_GAP = 16;

// Dot positions on a 3x3 grid (column, row), for faces 1-6.
struct Pip { uint8_t col, row; };
static const Pip FACE_1[] = {{1, 1}};
static const Pip FACE_2[] = {{0, 0}, {2, 2}};
static const Pip FACE_3[] = {{0, 0}, {1, 1}, {2, 2}};
static const Pip FACE_4[] = {{0, 0}, {2, 0}, {0, 2}, {2, 2}};
static const Pip FACE_5[] = {{0, 0}, {2, 0}, {1, 1}, {0, 2}, {2, 2}};
static const Pip FACE_6[] = {{0, 0}, {2, 0}, {0, 1}, {2, 1}, {0, 2}, {2, 2}};
static const Pip* const FACES[6] = {FACE_1, FACE_2, FACE_3, FACE_4, FACE_5, FACE_6};

static uint8_t diceIndex = 0;
static bool rolling = false;
static uint32_t rollEndsAt = 0;
static uint32_t nextFlickerAt = 0;
static bool haveResult = false;
static int result[MAX_COUNT];

static const DiceType& current() { return DICE[diceIndex]; }

static int rollOne() { return random(current().lo, current().hi + 1); }

static BoxSize boxSize() {
  const DiceType& d = current();
  if (d.count > 1) return SEVERAL;
  return d.dots ? ONE_DOTS : ONE_NUMBER;
}

static void drawName() {
  char buf[24];
  snprintf(buf, sizeof(buf), "<  %s  >", current().name);
  lcd().fillRect(0, NAME_Y, SCREEN_W, 24, ST77XX_BLACK);
  displayTextCentred(NAME_Y, buf, ST77XX_CYAN, 3);
}

static void drawDots(int x, int y, const BoxSize& b, int value, uint16_t colour) {
  if (value < 1 || value > 6) return;
  int step = b.w / 4;        // dots at 1/4, 2/4 and 3/4 across and down
  int r = b.w / 12;          // dot radius
  for (uint8_t i = 0; i < value; i++) {
    const Pip& p = FACES[value - 1][i];
    lcd().fillCircle(x + step * (p.col + 1), y + step * (p.row + 1), r, colour);
  }
}

// value < 0 draws "?" (no roll yet). `final` = the landed result (coloured);
// otherwise it's a flicker while rolling (grey).
static void drawDie(uint8_t i, int value, bool final) {
  const DiceType& d = current();
  BoxSize b = boxSize();
  int rowW = d.count * b.w + (d.count - 1) * BOX_GAP;
  int x = (SCREEN_W - rowW) / 2 + i * (b.w + BOX_GAP);
  int y = RESULT_TOP + (BODY_END - RESULT_TOP - b.h) / 2;
  uint16_t colour = DIE_COLOURS[i];
  uint16_t faceColour = (value >= 0 && final) ? colour : COL_DARK_GREY;

  lcd().fillRect(x + 3, y + 3, b.w - 6, b.h - 6, ST77XX_BLACK);  // wipe the old face
  lcd().drawRoundRect(x, y, b.w, b.h, b.radius, colour);
  lcd().drawRoundRect(x + 1, y + 1, b.w - 2, b.h - 2, b.radius - 1, colour);

  if (d.dots && value >= 0) {
    drawDots(x, y, b, value, faceColour);
    return;
  }
  char buf[8];
  snprintf(buf, sizeof(buf), value < 0 ? "?" : "%d", value);
  displayTextInBox(x, y, b.w, b.h, buf, faceColour, b.textSize);
}

static void drawResultArea() {
  lcd().fillRect(0, RESULT_TOP, SCREEN_W, BODY_END - RESULT_TOP, ST77XX_BLACK);
  for (uint8_t i = 0; i < current().count; i++) drawDie(i, haveResult ? result[i] : -1, true);
}

static void startRoll(uint32_t now) {
  rolling = true;
  rollEndsAt = now + ROLL_MS;
  nextFlickerAt = now;  // first flicker straight away
  if (calmMode()) {
    // No flashing: grey "?" while rolling instead of flickering numbers
    for (uint8_t i = 0; i < current().count; i++) drawDie(i, -1, false);
  }
}

static void enter(uint32_t) {
  rolling = false;
  drawName();
  drawResultArea();
#ifdef HAS_TEACHER_BUTTONS
  displayFooter("Arcade:roll 1:class 4:wait");  // master: BTN 1 this dice to all, BTN 4 wait
#else
  displayFooter("Arcade: roll  Hold: menu");
#endif
}

static void event(const InputEvent& ev, uint32_t now) {
  bool roll = ev.type == EventType::ENC_CLICK ||
              (ev.type == EventType::BTN_PRESS && ev.button == BTN_ARCADE);
  if (roll) {
    if (!rolling) startRoll(now);
    return;
  }
  if (rolling) return;  // can't change dice mid-roll

  // Turning past either end wraps round to the other end.
  if (ev.type == EventType::ENC_RIGHT) {
    diceIndex = (diceIndex + 1) % NUM_DICE;
  } else if (ev.type == EventType::ENC_LEFT) {
    diceIndex = (diceIndex + NUM_DICE - 1) % NUM_DICE;
  } else {
    return;
  }
  haveResult = false;  // old result belonged to the other dice
  drawName();
  drawResultArea();
}

static void update(uint32_t now) {
  if (!rolling) return;
  const DiceType& d = current();

  if ((int32_t)(now - rollEndsAt) >= 0) {
    rolling = false;
    haveResult = true;
    Serial.printf("dice: %s rolled", d.name);
    for (uint8_t i = 0; i < d.count; i++) {
      result[i] = rollOne();
      drawDie(i, result[i], true);
      Serial.printf(" %d", result[i]);
    }
    Serial.println();
    return;
  }

  if (!calmMode() && (int32_t)(now - nextFlickerAt) >= 0) {
    nextFlickerAt = now + FLICKER_MS;
    for (uint8_t i = 0; i < d.count; i++) drawDie(i, rollOne(), false);
  }
}

bool diceLed(uint32_t now, uint8_t& r, uint8_t& g, uint8_t& b) {
  if (calmMode()) return false;  // No flashing: LED stays as it is
  // Also check the time: if the student left mid-roll, update() stops running.
  if (!rolling || (int32_t)(now - rollEndsAt) >= 0) return false;
  // One smooth fade up and back down over the whole roll: no flashing.
  float t = (float)(now - (rollEndsAt - ROLL_MS)) / ROLL_MS;  // 0..1
  uint8_t level = (uint8_t)(LED_LEVEL * sinf(PI * t));
  r = g = b = level;
  return true;
}

uint8_t diceTypeIndex() { return diceIndex; }

void diceSetType(uint8_t index) {
  if (index >= NUM_DICE || index == diceIndex) return;
  diceIndex = index;
  haveResult = false;
  rolling = false;
}

const Screen diceScreen = {"DICE", enter, event, update};
