#include "remote/traffic_screen.h"

#include <Arduino.h>

#include "common/display.h"
#include "common/radio.h"
#include "remote/class_state.h"
#include "remote/link.h"

using namespace proto;

static const char* const WORDS[4] = {"", "Stuck", "Not sure", "All good"};
static const uint16_t COLOURS[4] = {COL_HINT, ST77XX_RED, ST77XX_ORANGE, ST77XX_GREEN};
// LED: gentle, not full brightness (common anode handled in led.cpp)
static const uint8_t LED[4][3] = {{0, 0, 0}, {60, 0, 0}, {60, 20, 0}, {0, 50, 0}};

static uint8_t selected = LIGHT_AMBER;  // where the knob is
static bool needDraw = true;

static constexpr int ROW_H = 54, GAP = 4, ROW_X = 16, ROW_W = SCREEN_W - 32;

static void sendLight() {
  LightMsg m = {};
  m.hdr.type = MsgType::LIGHT;
  m.hdr.remoteId = linkId();
  m.lightsNo = classState.lightsNo;
  m.light = classState.light;
  radioSend(linkMasterMac(), m);  // unicast; every PONG carries it too
}

// One row per colour: filled = what we've set; white frame = where the knob is
static void draw() {
  Adafruit_ST7789& tft = lcd();
  tft.fillRect(0, BODY_Y, SCREEN_W, BODY_END - BODY_Y, ST77XX_BLACK);
  for (uint8_t c = LIGHT_RED; c <= LIGHT_GREEN; c++) {
    int y = BODY_Y + 6 + (c - 1) * (ROW_H + GAP);
    bool set = classState.light == c;
    tft.fillRoundRect(ROW_X, y, ROW_W, ROW_H, 10, set ? COLOURS[c] : ST77XX_BLACK);
    tft.drawRoundRect(ROW_X, y, ROW_W, ROW_H, 10, COLOURS[c]);
    if (c == selected) {
      for (int k = 0; k < 3; k++)
        tft.drawRoundRect(ROW_X - 4 - k, y - 2 - k, ROW_W + 8 + 2 * k, ROW_H + 4 + 2 * k, 12,
                          ST77XX_WHITE);
    }
    displayTextInBox(ROW_X, y, ROW_W, ROW_H, WORDS[c], set ? ST77XX_BLACK : COLOURS[c], 3);
  }
  displayFooter("Turn: choose  Arcade: set");
}

static void enter(uint32_t) {
  if (classState.light != LIGHT_NONE) selected = classState.light;
  needDraw = true;
}

static void event(const InputEvent& ev, uint32_t) {
  if (ev.type == EventType::ENC_RIGHT && selected < LIGHT_GREEN) selected++;
  else if (ev.type == EventType::ENC_LEFT && selected > LIGHT_RED) selected--;
  else if (ev.type == EventType::ENC_CLICK ||
           (ev.type == EventType::BTN_PRESS && ev.button == BTN_ARCADE)) {
    // Pressing the one already set clears it again
    classState.light = classState.light == selected ? LIGHT_NONE : selected;
    sendLight();
    Serial.printf("traffic: %s\n", classState.light ? WORDS[classState.light] : "none");
  } else {
    return;
  }
  needDraw = true;
}

static void update(uint32_t) {
  if (!needDraw) return;
  needDraw = false;
  draw();
}

void lightsReceive(const LightsMsg& m) {
  if (m.lightsNo == classState.lightsNo) return;  // a resend we already have
  classState.lightsNo = m.lightsNo;
  classState.light = LIGHT_NONE;  // a new round: cleared
  needDraw = true;
  Serial.println("traffic: cleared by the teacher");
}

bool trafficLed(uint8_t& r, uint8_t& g, uint8_t& b) {
  uint8_t c = classState.light;
  if (c == LIGHT_NONE || c > LIGHT_GREEN) return false;
  r = LED[c][0];
  g = LED[c][1];
  b = LED[c][2];
  return true;
}

const Screen trafficScreen = {"TRAFFIC", enter, event, update};
