#include "common/display.h"

#include <Adafruit_GFX.h>
#include <SPI.h>

#include "common/pins.h"

static Adafruit_ST7789 tft(pins::LCD_CS, pins::LCD_DC, pins::LCD_RST);

static char statusText[16] = "";
static uint16_t statusColour = ST77XX_WHITE;
static char badgeText[12] = "";
static uint16_t badgeFill = 0;

// Right-hand part of the title bar, wiped whenever the status or badge changes.
// Titles must stay left of this (8 characters at size 2).
static constexpr int STATUS_AREA_X = 112;

Adafruit_ST7789& lcd() { return tft; }

int textWidth(const char* s, uint8_t size) { return strlen(s) * 6 * size; }

int inkWidth(const char* s, uint8_t size) {
  int w = textWidth(s, size);
  return w > 0 ? w - size : 0;  // drop the blank column after the last character
}

void displayTextInBox(int x, int y, int w, int h, const char* s, uint16_t fg, uint8_t size) {
  tft.setTextSize(size);
  tft.setTextColor(fg);
  tft.setCursor(x + (w - inkWidth(s, size)) / 2, y + (h - inkHeight(size)) / 2);
  tft.print(s);
}

void displayText(int x, int y, const char* s, uint16_t fg, uint8_t size, uint16_t bg) {
  tft.setTextSize(size);
  tft.setTextColor(fg, bg);  // background colour wipes the old text underneath
  tft.setCursor(x, y);
  tft.print(s);
}

void displayTextCentred(int y, const char* s, uint16_t fg, uint8_t size, uint16_t bg) {
  displayText((SCREEN_W - inkWidth(s, size)) / 2, y, s, fg, size, bg);
}

static bool backlightOn = true;

void displaySetBacklight(bool on) {
  backlightOn = on;
  digitalWrite(pins::LCD_BL, on ? HIGH : LOW);
}

bool displayBacklightOn() { return backlightOn; }

void displayBegin() {
  pinMode(pins::LCD_BL, OUTPUT);
  digitalWrite(pins::LCD_BL, HIGH);
  SPI.begin(pins::LCD_SCK, -1, pins::LCD_MOSI, pins::LCD_CS);
  tft.init(240, 320);
  tft.setRotation(1);  // landscape
  tft.fillScreen(ST77XX_BLACK);
}

static bool isBright(uint16_t c) {
  int r = (c >> 11) << 3, g = ((c >> 5) & 0x3F) << 2, b = (c & 0x1F) << 3;
  return (r * 3 + g * 6 + b) / 10 > 100;
}

static void drawStatus() {
  tft.fillRect(STATUS_AREA_X, 2, SCREEN_W - STATUS_AREA_X, 29, ST77XX_BLACK);
  int x = SCREEN_W - 8 - inkWidth(statusText, 2);
  displayText(x, 8, statusText, statusColour, 2);

  if (badgeText[0]) {
    int w = inkWidth(badgeText, 2) + 12;
    int bx = x - 10 - w;
    tft.fillRoundRect(bx, 4, w, 24, 5, badgeFill);
    displayTextInBox(bx, 4, w, 24, badgeText, isBright(badgeFill) ? ST77XX_BLACK : ST77XX_WHITE, 2);
  }
}

void displayHeader(const char* title) {
  tft.fillScreen(ST77XX_BLACK);
  displayText(8, 8, title, COL_TITLE, 2);
  tft.drawFastHLine(0, 32, SCREEN_W, COL_TITLE);
  drawStatus();
}

void displaySetStatus(const char* text, uint16_t colour, const char* badge, uint16_t fill) {
  if (!badge) badge = "";
  if (strcmp(text, statusText) == 0 && colour == statusColour &&
      strcmp(badge, badgeText) == 0 && (!badge[0] || fill == badgeFill)) {
    return;  // nothing changed: don't redraw
  }
  strncpy(statusText, text, sizeof(statusText) - 1);
  statusText[sizeof(statusText) - 1] = '\0';
  statusColour = colour;
  strncpy(badgeText, badge, sizeof(badgeText) - 1);
  badgeText[sizeof(badgeText) - 1] = '\0';
  badgeFill = fill;
  drawStatus();
}

void displayFooter(const char* hint) {
  tft.drawFastHLine(0, BODY_END + 1, SCREEN_W, COL_DARK_GREY);
  tft.fillRect(0, FOOTER_Y, SCREEN_W, 16, ST77XX_BLACK);
  displayTextCentred(FOOTER_Y, hint, COL_HINT, 2);
}

void displayError(const char* msg) {
  displayText(8, SCREEN_H - 20, msg, ST77XX_RED, 2);
}
