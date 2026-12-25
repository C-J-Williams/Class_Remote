// Class Quiz - the 2" ST7789 LCD (320x240 landscape), same on master and remotes.
// Owns the screen object and the title bar every screen shares:
//
//   +--------------------------------------------+
//   | TITLE                              status  |  0..32  title bar
//   +--------------------------------------------+
//   |                                            |  34..239  body (the screen's own)
//
// Screens draw their body with lcd() and the helpers below.

#pragma once
#include <Adafruit_ST7789.h>
#include <stdint.h>

constexpr int SCREEN_W = 320;
constexpr int SCREEN_H = 240;
constexpr int BODY_Y   = 34;   // first row below the title bar
constexpr int BODY_END = 212;  // body stops here; the hint line is below
constexpr int FOOTER_Y = 220;  // hint line ("Turn: choose  Click: open")

constexpr uint16_t COL_DARK_GREY = 0x39E7;
constexpr uint16_t COL_TITLE     = ST77XX_YELLOW;
constexpr uint16_t COL_HINT      = 0xC618;  // light grey, readable on black

Adafruit_ST7789& lcd();

void displayBegin();                    // backlight on, clear
void displaySetBacklight(bool on);      // the screen saver (ui.cpp) turns it off and on
bool displayBacklightOn();
void displayHeader(const char* title);  // clear whole screen, draw title bar + status

// Short text at the right of the title bar ("ID 3", "5 online"...), with an
// optional badge left of it: text on a coloured box ("GROUP 2" on blue).
// Cheap to call every loop: only redraws when something changes.
// Screen titles must be 8 characters or fewer to stay clear of this.
void displaySetStatus(const char* text, uint16_t colour, const char* badge = nullptr,
                      uint16_t badgeFill = 0);

void displayError(const char* msg);     // red line at the bottom of the screen

// Hint line at the bottom: what the knob/buttons do on this screen.
// Size 2 text, so keep it to 26 characters or fewer.
void displayFooter(const char* hint);

// Text helpers. size 1 = 6x8 px per character, size 2 = 12x16, size 3 = 18x24 ...
void displayText(int x, int y, const char* s, uint16_t fg, uint8_t size,
                 uint16_t bg = ST77XX_BLACK);
void displayTextCentred(int y, const char* s, uint16_t fg, uint8_t size,
                        uint16_t bg = ST77XX_BLACK);
int textWidth(const char* s, uint8_t size);

// The built-in font leaves a blank column right of each character and a blank
// row underneath. These measure only the visible part, for exact centring.
int inkWidth(const char* s, uint8_t size);
constexpr int inkHeight(uint8_t size) { return 7 * size; }

// Draw text centred (by its visible part) in the box x,y,w,h. No background
// fill: wipe the box first if old text needs clearing.
void displayTextInBox(int x, int y, int w, int h, const char* s, uint16_t fg, uint8_t size);
