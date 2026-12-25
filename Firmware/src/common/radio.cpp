#include "common/radio.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

const uint8_t BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// Room for every remote answering a PING at the same moment, with spare.
static constexpr int RX_QUEUE_LEN = 48;

static QueueHandle_t rxQueue = nullptr;
static bool started = false;
static uint16_t txSeq = 0;

static volatile uint32_t statSent = 0;
static volatile uint32_t statSendFailed = 0;
static volatile uint32_t statReceived = 0;
static volatile uint32_t statQueueFull = 0;
static volatile uint32_t statBad = 0;

// Runs in the Wi-Fi task, not in loop(): check, copy, get out.
static void onReceive(const uint8_t* mac, const uint8_t* data, int len) {
  if (len < (int)sizeof(proto::Header) || len > (int)proto::MAX_PACKET) {
    statBad++;
    return;
  }
  const proto::Header* h = reinterpret_cast<const proto::Header*>(data);
  if (h->magic != proto::PROTOCOL_MAGIC || h->version != proto::PROTOCOL_VERSION) {
    statBad++;
    return;
  }

  RadioPacket p;
  memcpy(p.mac, mac, 6);
  p.len = (uint8_t)len;
  memcpy(p.data, data, len);
  if (xQueueSend(rxQueue, &p, 0) == pdTRUE) {
    statReceived++;
  } else {
    statQueueFull++;
  }
}

// Also runs in the Wi-Fi task. Only unicast sends can fail here.
static void onSent(const uint8_t* mac, esp_now_send_status_t status) {
  if (status != ESP_NOW_SEND_SUCCESS) statSendFailed++;
}

static bool addPeer(const uint8_t mac[6]) {
  if (esp_now_is_peer_exist(mac)) return true;
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = proto::ESPNOW_CHANNEL;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;
  return esp_now_add_peer(&peer) == ESP_OK;
}

bool radioBegin() {
  if (started) return true;

  rxQueue = xQueueCreate(RX_QUEUE_LEN, sizeof(RadioPacket));
  if (!rxQueue) {
    Serial.println("radio: no memory for receive queue");
    return false;
  }

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();             // never join a network in class mode
  esp_wifi_set_ps(WIFI_PS_NONE); // radio always listening, so broadcasts aren't missed
  if (esp_wifi_set_channel(proto::ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE) != ESP_OK) {
    Serial.println("radio: could not set channel");
    return false;
  }

  if (esp_now_init() != ESP_OK) {
    Serial.println("radio: esp_now_init failed");
    return false;
  }
  esp_now_register_recv_cb(onReceive);
  esp_now_register_send_cb(onSent);

  if (!addPeer(BROADCAST_MAC)) {
    Serial.println("radio: could not add broadcast peer");
    return false;
  }

  started = true;
  Serial.printf("radio: ESP-NOW on channel %u, MAC %s, protocol v%u\n",
                proto::ESPNOW_CHANNEL, WiFi.macAddress().c_str(), proto::PROTOCOL_VERSION);
  return true;
}

bool radioSendRaw(const uint8_t* mac, proto::Header* msg, size_t len) {
  if (!started || len < sizeof(proto::Header) || len > proto::MAX_PACKET) return false;

  const uint8_t* to = mac ? mac : BROADCAST_MAC;
  if (!addPeer(to)) return false;

  msg->magic = proto::PROTOCOL_MAGIC;
  msg->version = proto::PROTOCOL_VERSION;
  msg->seq = ++txSeq;

  if (esp_now_send(to, reinterpret_cast<const uint8_t*>(msg), len) != ESP_OK) return false;
  statSent++;
  return true;
}

bool radioReceive(RadioPacket& out) {
  if (!started) return false;
  return xQueueReceive(rxQueue, &out, 0) == pdTRUE;
}

RadioStats radioStats() {
  return {statSent, statSendFailed, statReceived, statQueueFull, statBad};
}
