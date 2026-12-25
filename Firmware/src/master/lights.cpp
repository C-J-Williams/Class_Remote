#include "master/lights.h"

#include <Arduino.h>

#include "master/roster.h"

using namespace proto;

static constexpr uint32_t SEND_GAP_MS = 200;

static uint8_t light[MAX_REMOTES + 1];
static uint16_t lightsNo = 0;  // 0 until the first round starts
static uint16_t changeNo = 1;
static bool sendWanted = true;
static uint32_t sentAt = 0;

static void newRound() {
  static uint16_t n = 0;
  if (n == 0) n = (uint16_t)random(1, 60000);  // random start: see nextCommandNo() in roster
  if (++n == 0) n = 1;
  lightsNo = n;
  memset(light, LIGHT_NONE, sizeof(light));
  changeNo++;
  sendWanted = true;
}

static void set(uint8_t id, uint8_t colour) {
  if (id < 1 || id > MAX_REMOTES || colour > LIGHT_GREEN || light[id] == colour) return;
  light[id] = colour;
  changeNo++;
}

void lightsClear() {
  newRound();
  Serial.println("lights: cleared");
}

uint8_t lightsCount(Light colour) {
  uint8_t n = 0;
  for (uint8_t id = 1; id <= MAX_REMOTES; id++) {
    if (rosterInfo(id).state != RemoteState::ONLINE) continue;
    if (light[id] == colour) n++;
  }
  return n;
}

uint16_t lightsChangeNo() { return changeNo; }

void lightsUpdate(uint32_t now) {
  if (lightsNo == 0) newRound();
  if (!sendWanted || now - sentAt < SEND_GAP_MS) return;
  LightsMsg m = {};
  m.hdr.type = MsgType::LIGHTS;
  m.hdr.remoteId = ID_ALL;
  m.lightsNo = lightsNo;
  radioSend(nullptr, m);
  sentAt = now;
  sendWanted = false;
}

bool lightsHandle(const RadioPacket& p) {
  if (p.hdr().type != MsgType::LIGHT) return false;
  LightMsg m;
  if (!p.as(m)) return true;
  uint8_t id = rosterIdForMac(p.mac);
  if (id == ID_NONE || id != m.hdr.remoteId || m.lightsNo != lightsNo) return true;
  set(id, m.light);
  return true;
}

void lightsOnPong(uint8_t id, const PongMsg& m) {
  if (!lightsNo) return;
  if (m.lightsNo != lightsNo) {  // missed a clear (or just restarted)
    set(id, LIGHT_NONE);
    sendWanted = true;
    return;
  }
  set(id, m.light);
}
