#include "master/names_screen.h"

#include <Arduino.h>
#include <WebServer.h>  // part of the ESP32 Arduino core
#include <WiFi.h>
#include <esp_wifi.h>

#include "common/display.h"
#include "common/protocol.h"
#include "master/classes.h"
#include "secrets.h"  // NAMES_WIFI_SSID, NAMES_WIFI_PASSWORD (not in git)

static_assert(sizeof(NAMES_WIFI_PASSWORD) - 1 >= 8, "Wi-Fi password: at least 8 characters");

static WebServer server(80);
static bool wifiOn = false;
static char savedText[32] = "";  // shown on the master after a save
static uint8_t drawnPhones = 255;
static bool needDraw = true;

// ---------- The web page ----------

static String escape(const char* s) {  // for HTML
  String out;
  for (; *s; s++) {
    switch (*s) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      default:  out += *s;
    }
  }
  return out;
}

static void sendPage() {
  // Which class: the one asked for, else the first set up, else the first free
  int c = -1;
  if (server.hasArg("c")) c = server.arg("c").toInt();
  if (c < 0 || c >= NUM_CLASSES) {
    c = -1;
    for (uint8_t i = 0; i < NUM_CLASSES && c < 0; i++)
      if (classUsed(i)) c = i;
    if (c < 0) c = 0;
  }
  int freeSlot = firstFreeClass();
  String h;
  h.reserve(4000);
  h += F("<!DOCTYPE html><html><head><meta charset='utf-8'>"
         "<meta name='viewport' content='width=device-width,initial-scale=1'>"
         "<title>Class Quiz names</title><style>"
         "body{font-family:sans-serif;margin:16px;max-width:560px}"
         "nav a{display:inline-block;padding:8px 12px;margin:0 6px 6px 0;border:1px solid #888;"
         "border-radius:6px;text-decoration:none;color:#000}"
         "nav a.on{background:#ffd400;border-color:#c90}"
         "input,textarea{font-size:18px;width:100%;box-sizing:border-box;padding:8px}"
         "textarea{height:60vh}button{font-size:20px;padding:10px 24px;margin-top:10px}"
         ".ok{background:#d4f7d4;padding:8px;border-radius:6px}small{color:#555}"
         "</style></head><body><h2>Class Quiz: class lists</h2><nav>");
  // Only the classes set up, the one being edited, and "+ New class"
  for (uint8_t i = 0; i < NUM_CLASSES; i++) {
    if (!classUsed(i) && i != c) continue;
    h += "<a href='/?c=" + String(i) + "'" + (i == c ? " class='on'" : "") + ">";
    h += className(i)[0] ? escape(className(i)) : String("New class");
    h += " (" + String(classSize(i)) + ")</a>";
  }
  if (freeSlot >= 0 && freeSlot != c) {
    h += "<a href='/?c=" + String(freeSlot) + "'>+ New class</a>";
  }
  h += F("</nav>");
  if (server.hasArg("deleted")) h += F("<p class='ok'>Class deleted.</p>");
  if (server.hasArg("saved")) {
    h += "<p class='ok'>Saved: " + server.arg("saved") + " names.</p>";
  }
  h += "<form method='post' action='/save'><input type='hidden' name='c' value='" + String(c) + "'>";
  h += F("<p><label>Class name (up to 8 letters, e.g. 7B)<br><input name='cname' maxlength='8' value='");
  h += escape(className(c));
  h += F("'></label></p><p><label>Students, one per line (up to 40; 10 letters each)<br>"
         "<textarea name='names' spellcheck='false'>");
  for (uint8_t i = 0; i < classSize(c); i++) {
    h += escape(studentName(c, i));
    h += '\n';
  }
  h += F("</textarea></label></p><button type='submit'>Save</button></form>");
  if (classUsed(c)) {
    h += "<form method='post' action='/delete' onsubmit=\"return confirm('Delete this class "
         "and all its names?')\"><input type='hidden' name='c' value='" + String(c) + "'>"
         "<button type='submit' style='background:#fdd'>Delete this class</button></form>";
  }
  h += F("<p><small>First names are best; add an initial if two are the same. Accents and "
         "emoji are left out (the remotes can't show them). Longer names are cut to 10 "
         "letters.</small></p></body></html>");
  server.send(200, "text/html", h);
}

static void handleDelete() {
  uint8_t c = server.arg("c").toInt();
  if (c < NUM_CLASSES) classDelete(c);
  snprintf(savedText, sizeof(savedText), "Class deleted");
  needDraw = true;
  server.sendHeader("Location", "/?deleted=1");
  server.send(303, "text/plain", "Deleted");
}

static void handleSave() {
  uint8_t c = server.arg("c").toInt();
  if (c >= NUM_CLASSES) c = 0;
  String text = server.arg("names");
  text.replace("\r", "");
  uint8_t n = classSave(c, server.arg("cname").c_str(), text.c_str());
  snprintf(savedText, sizeof(savedText), "Saved %s: %u names",
           className(c)[0] ? className(c) : "class", n);
  needDraw = true;
  server.sendHeader("Location", "/?c=" + String(c) + "&saved=" + String(n));
  server.send(303, "text/plain", "Saved");
}

// ---------- Wi-Fi on / off ----------

static void wifiStart() {
  if (wifiOn) return;
  WiFi.mode(WIFI_AP_STA);  // the station side keeps ESP-NOW working
  // Same channel as ESP-NOW, so the remotes stay connected; 2 devices at most
  WiFi.softAP(NAMES_WIFI_SSID, NAMES_WIFI_PASSWORD, proto::ESPNOW_CHANNEL, 0, 2);
  server.on("/", HTTP_GET, sendPage);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/delete", HTTP_POST, handleDelete);
  server.onNotFound(sendPage);
  server.begin();
  wifiOn = true;
  Serial.printf("names: Wi-Fi \"%s\" on, http://%s\n", NAMES_WIFI_SSID,
                WiFi.softAPIP().toString().c_str());
}

static void wifiStop() {
  if (!wifiOn) return;
  server.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_set_channel(proto::ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);  // back to class mode
  wifiOn = false;
  Serial.println("names: Wi-Fi off");
}

// ---------- Screen ----------

static void draw() {
  needDraw = false;
  lcd().fillRect(0, BODY_Y, SCREEN_W, BODY_END - BODY_Y, ST77XX_BLACK);
  // The password is shown on purpose: the network is only on while this
  // screen is open, and only reaches the class lists.
  char buf[40];
  displayText(8, BODY_Y + 4, "1. Join Wi-Fi:", COL_HINT, 2);
  displayText(8, BODY_Y + 24, NAMES_WIFI_SSID, ST77XX_YELLOW, 2);
  displayText(8, BODY_Y + 50, "Password:", COL_HINT, 2);
  displayText(8, BODY_Y + 70, NAMES_WIFI_PASSWORD, ST77XX_YELLOW, 2);
  displayText(8, BODY_Y + 98, "2. Open in a browser:", COL_HINT, 2);
  displayText(8, BODY_Y + 118, "192.168.4.1", ST77XX_YELLOW, 3);
  if (savedText[0]) snprintf(buf, sizeof(buf), "%s", savedText);
  else snprintf(buf, sizeof(buf), "%u connected", drawnPhones);
  displayTextInBox(0, BODY_Y + 152, SCREEN_W, 22, buf, savedText[0] ? ST77XX_GREEN : ST77XX_CYAN, 2);
}

static void enter(uint32_t) {
  wifiStart();
  savedText[0] = '\0';
  drawnPhones = 255;
  needDraw = true;
  displayFooter("Hold: menu (Wi-Fi off)");
}

static void update(uint32_t) {
  uint8_t phones = WiFi.softAPgetStationNum();
  if (phones != drawnPhones) {
    drawnPhones = phones;
    needDraw = true;
  }
  if (needDraw) draw();
}

void namesUpdate(uint32_t) {
  if (!wifiOn) return;
  if (uiCurrent() != &namesScreen) {  // left the screen: Wi-Fi off
    wifiStop();
    return;
  }
  server.handleClient();
}

const Screen namesScreen = {"NAMES", enter, nullptr, update};
