#include "common/ui.h"

#include <Arduino.h>

#include "common/display.h"

static const Screen* menuScreenPtr = nullptr;
static const Screen* current = nullptr;

static constexpr uint32_t WAKE_IGNORE_MS = 300;  // knob clicks right after waking are ignored
static uint32_t screenTimeoutMs = 0;
static uint32_t lastActivity = 0;
static uint32_t wokeAt = 0;

void uiSetScreenTimeout(uint32_t ms) { screenTimeoutMs = ms; }

void uiWake(uint32_t now) {
  lastActivity = now;
  if (!displayBacklightOn()) {
    displaySetBacklight(true);
    Serial.println("ui: screen on");
  }
}

bool uiInputActive(uint32_t now) {
  if (!displayBacklightOn()) {
    uiWake(now);
    wokeAt = now;  // only an input wake ignores what follows (a GO from the
    return false;  // master must not swallow the press that answers it)
  }
  lastActivity = now;
  return wokeAt == 0 || now - wokeAt >= WAKE_IGNORE_MS;  // the rest of that knob turn
}

void uiShow(const Screen* s, uint32_t now) {
  if (!s) return;
  uiWake(now);
  current = s;
  Serial.printf("ui: %s\n", s->title);
  displayHeader(s->title);
  if (s->enter) s->enter(now);
}

void uiBegin(const Screen* menu, const Screen* first, uint32_t now) {
  menuScreenPtr = menu;
  uiShow(first ? first : menu, now);
}

void uiEvent(const InputEvent& ev, uint32_t now) {
  if (ev.type == EventType::ENC_HOLD && current != menuScreenPtr) {
    uiShow(menuScreenPtr, now);
    return;
  }
  if (current && current->event) current->event(ev, now);
}

void uiUpdate(uint32_t now) {
  if (current && current->update) current->update(now);
  if (screenTimeoutMs && displayBacklightOn() && now - lastActivity >= screenTimeoutMs) {
    displaySetBacklight(false);
    Serial.println("ui: screen off (no activity)");
  }
}

const Screen* uiCurrent() { return current; }
