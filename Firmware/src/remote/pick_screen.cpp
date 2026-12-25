#include "remote/pick_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "common/groups.h"
#include "common/settings.h"
#include "remote/name_screen.h"

// Normal: lively effects - the LED fades round the rainbow while picking, and
// PICKED! flashes the whole screen and the LED. These are faster than the WCAG
// "3 flashes a second" guideline, so for a student sensitive to flashing
// light the teacher turns on "No flashing" (Settings): then nothing flashes,
// the screen and LED just change colour and stay steady.
static constexpr uint32_t SPIN_GIVE_UP_MS = 8000;   // no result by then: stop spinning
static constexpr uint32_t CELEBRATE_MS    = 10000;  // how long PICKED! flashes
static constexpr uint32_t FLASH_STEP_MS   = 300;    // PICKED! screen + LED on/off
static constexpr uint32_t RAINBOW_MS      = 1500;   // one trip round the rainbow while picking
static constexpr uint32_t DOTS_STEP_MS    = 300;    // "Picking." "Picking.." ...

static constexpr uint16_t PICKED_COLOUR = ST77XX_YELLOW;  // a picked remote; a picked group uses its colour

enum class State : uint8_t { IDLE, SPIN, RESULT };
static State state = State::IDLE;
static uint32_t startedAt = 0;
static proto::PickKind kind = proto::PickKind::REMOTE;
static uint8_t value = 0;
static bool me = false;

static bool needFullDraw = true;
static int drawnDots = -1;
static int drawnFlash = -1;   // PICKED! flash step on screen (-2 = steady)

static const int BODY_H = BODY_END - BODY_Y;

static void clearBody(uint16_t c) { lcd().fillRect(0, BODY_Y, SCREEN_W, BODY_H, c); }

static bool groupPick() { return kind == proto::PickKind::GROUP && value != 0; }

// The colour of the pick: yellow for a remote, the team's colour for a group
static void pickedRgb(uint8_t& r, uint8_t& g, uint8_t& b) {
  if (groupPick()) {
    const GroupInfo& gi = groupInfo(value);
    if (gi.r || gi.g || gi.b) {
      r = gi.r; g = gi.g; b = gi.b;
      return;
    }
  }
  r = 255; g = 200; b = 0;  // yellow
}

static uint16_t pickedColour() {
  if (!groupPick()) return PICKED_COLOUR;
  uint8_t r, g, b;
  pickedRgb(r, g, b);
  return lcd().color565(r, g, b);
}

static bool isBright(uint16_t c) {
  int r = (c >> 11) << 3, g = ((c >> 5) & 0x3F) << 2, b = (c & 0x1F) << 3;
  return (r * 3 + g * 6 + b) / 10 > 100;
}

// PICKED! screen: the pick colour with dark (or light) text, or (flash
// off-step) black with the text in the pick colour
static void drawPicked(bool on) {
  uint16_t c = pickedColour();
  uint16_t ink = isBright(c) ? ST77XX_BLACK : ST77XX_WHITE;
  uint16_t bg = on ? c : ST77XX_BLACK;
  uint16_t fg = on ? ink : c;
  clearBody(bg);
  displayTextInBox(0, BODY_Y + 20, SCREEN_W, 70, "PICKED!", fg, 6);
  displayTextInBox(0, BODY_Y + 100, SCREEN_W, 40, groupPick() ? "Your group!" : "Your turn!", fg, 3);
}

static void drawDots(int n) {
  static const char* DOTS[] = {"Picking", "Picking.", "Picking..", "Picking..."};
  lcd().fillRect(0, BODY_Y + 60, SCREEN_W, 40, ST77XX_BLACK);
  displayText((SCREEN_W - inkWidth("Picking...", 4)) / 2, BODY_Y + 64, DOTS[n % 4], ST77XX_CYAN, 4);
  drawnDots = n;
}

static void drawFull() {
  needFullDraw = false;
  switch (state) {
    case State::IDLE:
      // ready: the master has sent the class here, or no pick yet
      clearBody(ST77XX_BLACK);
      displayTextInBox(0, BODY_Y + 30, SCREEN_W, 50, "Get ready!", ST77XX_CYAN, 5);
      displayTextInBox(0, BODY_Y + 100, SCREEN_W, 30, "Waiting for the pick", COL_HINT, 2);
      break;

    case State::SPIN:
      clearBody(ST77XX_BLACK);
      drawDots(0);
      break;

    case State::RESULT:
      if (me) {
        drawPicked(true);  // update() does the flashing
        drawnFlash = -1;
      } else {
        clearBody(ST77XX_BLACK);
        displayTextInBox(0, BODY_Y + 10, SCREEN_W, 30, "Picked:", COL_HINT, 3);
        if (kind == proto::PickKind::GROUP) {
          const GroupInfo& g = groupInfo(value);
          uint16_t c = lcd().color565(g.r, g.g, g.b);
          if (c == ST77XX_BLACK) c = ST77XX_WHITE;
          displayTextInBox(0, BODY_Y + 50, SCREEN_W, 60, g.name, c, 6);
          displayTextInBox(0, BODY_Y + 115, SCREEN_W, 30, "group", c, 3);
        } else {
          char buf[16];
          snprintf(buf, sizeof(buf), "%s", remoteLabel(value));  // the student's name, or "ID 3"
          uint8_t size = 6;
          while (size > 2 && inkWidth(buf, size) > SCREEN_W - 8) size--;
          displayTextInBox(0, BODY_Y + 50, SCREEN_W, 60, buf, ST77XX_WHITE, size);
        }
      }
      break;
  }
}

static void enter(uint32_t) {
  needFullDraw = true;
  drawFull();
  displayFooter("Hold: menu");
}

static void update(uint32_t now) {
  uint32_t t = now - startedAt;
  if (state == State::SPIN && t > SPIN_GIVE_UP_MS) {
    state = State::IDLE;
    needFullDraw = true;
  }
  if (needFullDraw) drawFull();

  if (state == State::SPIN) {
    int n = t / DOTS_STEP_MS;
    if (n != drawnDots) drawDots(n);
  }

  // PICKED!: whole screen flashes colour/black, then stays that colour (yellow,
  // or the team colour for a group). No flashing: steady from the start.
  if (state == State::RESULT && me) {
    int step = (calmMode() || t >= CELEBRATE_MS) ? -2 : (int)(t / FLASH_STEP_MS);
    if (step != drawnFlash) {
      if (drawnFlash != -1 || step != 0) drawPicked(step == -2 || step % 2 == 0);
      drawnFlash = step;
    }
  }
}

void pickReady() {
  state = State::IDLE;
  needFullDraw = true;
}

void pickSpin(uint32_t now) {
  state = State::SPIN;
  startedAt = now;
  needFullDraw = true;
}

void pickResult(proto::PickKind k, uint8_t v, bool isMe, uint32_t now) {
  state = State::RESULT;
  kind = k;
  value = v;
  me = isMe;
  startedAt = now;
  needFullDraw = true;
}

// Rainbow: position 0..1 to a colour, fading smoothly red > yellow > green >
// cyan > blue > purple > back to red. No black in between, so no flashing.
static void rainbow(float pos, uint8_t& r, uint8_t& g, uint8_t& b) {
  float x = pos * 6.0f;
  int part = (int)x % 6;
  float f = x - (int)x;
  uint8_t up = (uint8_t)(255 * f), down = (uint8_t)(255 * (1 - f));
  switch (part) {
    case 0:  r = 255;  g = up;   b = 0;    break;  // red -> yellow
    case 1:  r = down; g = 255;  b = 0;    break;  // yellow -> green
    case 2:  r = 0;    g = 255;  b = up;   break;  // green -> cyan
    case 3:  r = 0;    g = down; b = 255;  break;  // cyan -> blue
    case 4:  r = up;   g = 0;    b = 255;  break;  // blue -> purple
    default: r = 255;  g = 0;    b = down; break;  // purple -> red
  }
}

bool pickLed(uint32_t now, uint8_t& r, uint8_t& g, uint8_t& b) {
  uint32_t t = now - startedAt;
  if (state == State::SPIN) {
    if (calmMode()) {
      r = 0; g = 150; b = 200;  // steady cyan
    } else {
      rainbow((float)(t % RAINBOW_MS) / RAINBOW_MS, r, g, b);
    }
    return true;
  }
  if (state == State::RESULT && me && t < CELEBRATE_MS) {
    // flashes on/off with the screen; steady in No flashing
    bool on = calmMode() || (t / FLASH_STEP_MS) % 2 == 0;
    pickedRgb(r, g, b);  // yellow, or the team colour
    if (!on) r = g = b = 0;
    return true;
  }
  return false;  // LED back to normal
}

const Screen pickScreen = {"PICKER", enter, nullptr, update};
