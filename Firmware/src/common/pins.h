// Class Quiz - breadboard prototype pin map (tested with Hardware_Test/hw_test).
// Matches the table in Documentation/Pinout.md.

#pragma once

namespace pins {

// ST7789 2" LCD, 240x320, SPI. Used landscape (setRotation(1)).
constexpr int LCD_SCK  = 18;
constexpr int LCD_MOSI = 23;
constexpr int LCD_RST  = 4;
constexpr int LCD_DC   = 2;   // strapping pin - nothing else on it
constexpr int LCD_CS   = 5;   // strapping pin - nothing else on it
constexpr int LCD_BL   = 21;  // HIGH = backlight on

// Push buttons: external pull-downs. pinMode INPUT, HIGH = pressed.
constexpr int BTN1   = 27;
constexpr int BTN2   = 32;
constexpr int BTN3   = 33;
constexpr int BTN4   = 19;
constexpr int ARCADE = 13;

// Rotary encoder. A/B are input-only pins with external pull-ups.
constexpr int ENC_A  = 34;
constexpr int ENC_B  = 35;
constexpr int ENC_SW = 14;  // INPUT_PULLUP, LOW = pressed

// RGB LED, common anode: analogWrite(pin, 255 - level).
constexpr int LED_R = 25;
constexpr int LED_G = 26;
constexpr int LED_B = 22;

}  // namespace pins
