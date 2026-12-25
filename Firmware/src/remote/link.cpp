#include "remote/link.h"

#include <Arduino.h>
#include <esp_wifi.h>

#include "common/settings.h"
#include "remote/class_state.h"

using namespace proto;

// HELLO is resent every 2 s plus up to 1 s of random extra, so 30 remotes
// switched on together don't keep talking over each other.
static constexpr uint32_t HELLO_EVERY_MS     = 2000;
static constexpr uint32_t HELLO_JITTER_MS    = 1000;
static constexpr uint32_t FIRST_HELLO_MAX_MS = 500;
// PONG goes out 0-150 ms after the PING, for the same reason.
static constexpr uint32_t PONG_JITTER_MS     = 150;
// The master pings every 3 s, so 10 s of silence means it's gone or out of range.
static constexpr uint32_t MASTER_LOST_MS     = 10000;

static uint8_t myMac[6];
static uint8_t myId = ID_NONE;
static uint8_t masterMac[6];
static bool haveMaster = false;
static uint32_t nextHelloAt = 0;
static uint32_t masterHeardAt = 0;

static bool pongPending = false;
static uint16_t pongForSeq = 0;
static uint32_t pongAt = 0;

static void printMac(const uint8_t m[6]) {
  Serial.printf("%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

void linkBegin() {
  if (!radioBegin()) {
    Serial.println("link: radio failed to start");
    return;
  }
  esp_wifi_get_mac(WIFI_IF_STA, myMac);
  nextHelloAt = millis() + random(0, FIRST_HELLO_MAX_MS);
}

static void sendHello(uint32_t now) {
  HelloMsg m = {};
  m.hdr.type = MsgType::HELLO;
  m.hdr.remoteId = myId;  // ID_NONE until we've had one
  if (radioSend(nullptr, m)) {
    Serial.println("link: HELLO sent, waiting for master");
  } else {
    Serial.println("link: HELLO send failed");
  }
  nextHelloAt = now + HELLO_EVERY_MS + random(0, HELLO_JITTER_MS);
}

static void sendPong() {
  PongMsg m = {};
  m.hdr.type = MsgType::PONG;
  m.hdr.remoteId = myId;
  m.pingSeq = pongForSeq;
  m.r = classState.r;  // the class colour, not whatever the LED is showing this moment
  m.g = classState.g;
  m.b = classState.b;
  m.pickNo = classState.pickNo;
  m.flags = calmMode() ? FLAG_CALM : 0;
  m.screenCmdNo = classState.screenCmdNo;
  m.dealNo = classState.dealNo;
  m.group = classState.group;
  m.qNo = classState.qNo;
  m.qStep = classState.qStep;
  m.answer = classState.answer;
  m.scoresNo = classState.scoresNo;
  m.lightsNo = classState.lightsNo;
  m.light = classState.light;
  m.helpWant = classState.helpWant;
  m.helpReq = classState.helpReq;
  m.helpQueueNo = classState.helpQueueNo;
  m.namesNo = classState.namesNo;
  m.claimsNo = classState.claimsNo;
  radioSend(masterMac, m);  // unicast: ESP-NOW acknowledges and retries
}

void linkUpdate(uint32_t now) {
  if (!haveMaster) {
    if ((int32_t)(now - nextHelloAt) >= 0) sendHello(now);
    return;
  }
  if (pongPending && (int32_t)(now - pongAt) >= 0) {
    pongPending = false;
    sendPong();
  }
}

bool linkIsForMe(const RadioPacket& p) {
  if (!haveMaster || memcmp(p.mac, masterMac, 6) != 0) return false;
  uint8_t to = p.hdr().remoteId;
  return to == ID_ALL || to == myId;
}

static void handleAssignId(const RadioPacket& p) {
  AssignIdMsg m;
  if (!p.as(m)) return;                       // too short: ignore
  if (memcmp(m.mac, myMac, 6) != 0) return;   // for another remote
  uint8_t id = m.hdr.remoteId;
  if (id == ID_NONE || id > MAX_REMOTES) return;

  if (haveMaster && id == myId && memcmp(masterMac, p.mac, 6) == 0) return;  // repeat

  myId = id;
  memcpy(masterMac, p.mac, 6);
  haveMaster = true;
  masterHeardAt = millis();
  Serial.printf("link: I am remote %u, master is ", myId);
  printMac(masterMac);
  Serial.println();
}

bool linkHandle(const RadioPacket& p, uint32_t now) {
  if (haveMaster && memcmp(p.mac, masterMac, 6) == 0) masterHeardAt = now;
  switch (p.hdr().type) {
    case MsgType::ASSIGN_ID:
      handleAssignId(p);
      return true;
    case MsgType::PING:
      if (linkIsForMe(p)) {
        pongPending = true;  // a newer PING replaces an unanswered one
        pongForSeq = p.hdr().seq;
        pongAt = now + random(0, PONG_JITTER_MS);
      }
      return true;
    case MsgType::HELLO:
      return true;  // another remote joining: nothing to do with us
    default:
      return false;
  }
}

uint8_t linkId() { return myId; }

const uint8_t* linkMasterMac() { return masterMac; }

bool linkHasMaster() { return haveMaster; }

bool linkMasterHeard(uint32_t now) {
  return haveMaster && now - masterHeardAt < MASTER_LOST_MS;
}
