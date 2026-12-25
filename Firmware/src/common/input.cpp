#include "common/input.h"

#include <Arduino.h>

#include "common/pins.h"

static constexpr uint32_t DEBOUNCE_MS = 25;
static constexpr uint32_t HOLD_MS = 1000;
// Encoder edges per detent ("click" you feel). This encoder gives 2. If one click
// moves two items, make it 4; if it needs two clicks to move one, make it 2.
static constexpr int32_t STEPS_PER_CLICK = 2;

// ---------- Buttons (external pull-downs: HIGH = pressed) ----------
static const int BTN_PINS[NUM_BUTTONS] = {pins::BTN1, pins::BTN2, pins::BTN3, pins::BTN4,
                                          pins::ARCADE};
static const char* BTN_NAMES[NUM_BUTTONS] = {"BTN 1", "BTN 2", "BTN 3", "BTN 4", "ARCADE"};

#ifdef HAS_TEACHER_BUTTONS
static constexpr uint8_t FIRST_BUTTON = BTN_1;       // master: buttons 1-4 + arcade
#else
static constexpr uint8_t FIRST_BUTTON = BTN_ARCADE;  // kids' remote: arcade only
#endif

struct Debounced {
  bool pressed;
  bool lastRead;
  uint32_t changedAt;
};

static Debounced btn[NUM_BUTTONS];
static Debounced encSw;
static uint32_t encSwDownAt = 0;
static bool encHoldSent = false;

// ---------- Encoder (quadrature, read in an interrupt) ----------
static volatile int32_t encRaw = 0;
static volatile uint8_t encPrev = 0;
static int32_t encUsed = 0;  // raw count already turned into events

// (previous state << 2 | current state) -> -1, 0 or +1
static const int8_t QEM[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};

static void IRAM_ATTR encoderISR() {
  uint8_t cur = (digitalRead(pins::ENC_A) << 1) | digitalRead(pins::ENC_B);
  encRaw += QEM[(encPrev << 2) | cur];
  encPrev = cur;
}

// ---------- Event queue ----------
static constexpr uint8_t QUEUE_LEN = 16;
static InputEvent queue[QUEUE_LEN];
static uint8_t qHead = 0, qCount = 0;

static void push(EventType type, Button b = NUM_BUTTONS) {
  if (qCount == QUEUE_LEN) return;  // full: drop (loop() is badly behind)
  queue[(qHead + qCount) % QUEUE_LEN] = {type, b};
  qCount++;
}

// Debounce one input. Returns true when its steady state has just changed.
static bool debounce(Debounced& d, bool reading, uint32_t now) {
  if (reading != d.lastRead) {
    d.lastRead = reading;
    d.changedAt = now;
  }
  if (reading != d.pressed && now - d.changedAt >= DEBOUNCE_MS) {
    d.pressed = reading;
    return true;
  }
  return false;
}

void inputBegin() {
  for (uint8_t i = FIRST_BUTTON; i < NUM_BUTTONS; i++) {
    pinMode(BTN_PINS[i], INPUT);  // NOT INPUT_PULLUP: the board has pull-downs
    bool r = digitalRead(BTN_PINS[i]) == HIGH;
    btn[i] = {r, r, 0};           // held at boot: no event
  }

  pinMode(pins::ENC_A, INPUT);    // 34/35: input-only, external pull-ups
  pinMode(pins::ENC_B, INPUT);
  pinMode(pins::ENC_SW, INPUT_PULLUP);  // knob push switches to GND: LOW = pressed
  bool sw = digitalRead(pins::ENC_SW) == LOW;
  encSw = {sw, sw, 0};
  encHoldSent = sw;               // held at boot: no click or hold

  encPrev = (digitalRead(pins::ENC_A) << 1) | digitalRead(pins::ENC_B);
  attachInterrupt(digitalPinToInterrupt(pins::ENC_A), encoderISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(pins::ENC_B), encoderISR, CHANGE);
}

void inputUpdate(uint32_t now) {
  // Buttons
  for (uint8_t i = FIRST_BUTTON; i < NUM_BUTTONS; i++) {
    if (debounce(btn[i], digitalRead(BTN_PINS[i]) == HIGH, now) && btn[i].pressed) {
      push(EventType::BTN_PRESS, (Button)i);
    }
  }

  // Knob push: click on release, or hold after HOLD_MS (then no click)
  if (debounce(encSw, digitalRead(pins::ENC_SW) == LOW, now)) {
    if (encSw.pressed) {
      encSwDownAt = now;
      encHoldSent = false;
    } else if (!encHoldSent) {
      push(EventType::ENC_CLICK);
    }
  }
  if (encSw.pressed && !encHoldSent && now - encSwDownAt >= HOLD_MS) {
    encHoldSent = true;
    push(EventType::ENC_HOLD);
  }

  // Knob turn: one event per detent
  int32_t raw = encRaw;  // 32-bit read is atomic on ESP32
  while (raw - encUsed >= STEPS_PER_CLICK) {
    encUsed += STEPS_PER_CLICK;
    push(EventType::ENC_RIGHT);
  }
  while (raw - encUsed <= -STEPS_PER_CLICK) {
    encUsed -= STEPS_PER_CLICK;
    push(EventType::ENC_LEFT);
  }
}

bool inputNext(InputEvent& out) {
  if (qCount == 0) return false;
  out = queue[qHead];
  qHead = (qHead + 1) % QUEUE_LEN;
  qCount--;
  return true;
}

const char* buttonName(Button b) { return b < NUM_BUTTONS ? BTN_NAMES[b] : "?"; }

const char* eventName(EventType t) {
  switch (t) {
    case EventType::BTN_PRESS: return "BTN_PRESS";
    case EventType::ENC_LEFT:  return "ENC_LEFT";
    case EventType::ENC_RIGHT: return "ENC_RIGHT";
    case EventType::ENC_CLICK: return "ENC_CLICK";
    case EventType::ENC_HOLD:  return "ENC_HOLD";
  }
  return "?";
}
