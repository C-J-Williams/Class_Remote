// Class Quiz - ESP-NOW radio, shared by the master and the remotes.
//
// The only code that talks to ESP-NOW. Everything else uses:
//   radioBegin()          once in setup()
//   radioSend(mac, msg)   send a protocol.h message (mac = nullptr: broadcast)
//   radioReceive(pkt)     call from loop(); true when a packet was waiting
//
// Received packets are checked (magic, version, size) and put in a queue by the
// ESP-NOW callback, so loop() handles them later. Nothing slow ever runs inside
// the callback.

#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/protocol.h"

extern const uint8_t BROADCAST_MAC[6];

struct RadioPacket {
  uint8_t mac[6];                      // who sent it
  uint8_t len;                         // bytes in data
  uint8_t data[proto::MAX_PACKET];

  const proto::Header& hdr() const { return *reinterpret_cast<const proto::Header*>(data); }

  // Copy the packet into a message struct. False if the packet is too short.
  template <class T>
  bool as(T& out) const {
    if (len < sizeof(T)) return false;
    memcpy(&out, data, sizeof(T));
    return true;
  }
};

struct RadioStats {
  uint32_t sent;              // packets handed to ESP-NOW
  uint32_t sendFailed;        // unicast packets nobody acknowledged (broadcasts always "succeed")
  uint32_t received;          // good packets put in the queue
  uint32_t droppedQueueFull;  // good packets lost because loop() fell behind
  uint32_t droppedBad;        // wrong magic/version/size (e.g. a board with old firmware)
};

// Wi-Fi station mode on proto::ESPNOW_CHANNEL (never joins a network), ESP-NOW on.
bool radioBegin();

// Send a message whose first member is `proto::Header hdr`. Set hdr.type and
// hdr.remoteId first; magic, version and seq are filled in here.
// mac = nullptr broadcasts. A unicast MAC is added as a peer automatically.
bool radioSendRaw(const uint8_t* mac, proto::Header* msg, size_t len);

template <class T>
bool radioSend(const uint8_t* mac, T& msg) {
  return radioSendRaw(mac, &msg.hdr, sizeof(T));
}

// Non-blocking. True and fills `out` if a packet was waiting.
bool radioReceive(RadioPacket& out);

RadioStats radioStats();
