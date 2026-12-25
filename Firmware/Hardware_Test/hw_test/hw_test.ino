/*
  Class Quiz - breadboard prototype hardware test
  Board: ESP32-WROOM-32D

  Tests: 4 push buttons, arcade button, ST7789 LCD, rotary encoder (turn + push), RGB LED.

  Wiring (as built on the breadboard)
  -----------------------------------
  LCD (ST7789, SPI)   SCL/SCK 18, SDA/MOSI 23, RST 4, DC 2, CS 5, BL 21
  Buttons             BTN1 27, BTN2 32, BTN3 33, BTN4 19, ARCADE 13
                      External pull-down resistors: released = LOW, pressed = HIGH
  Encoder             CLK 34, DT 35 (input-only pins, need pull-ups: module or 10k to 3.3V)
                      SW 14 (switches to GND, internal pull-up: pressed = LOW)
  RGB LED             Common anode (+) to 3.3V. R 25, G 26, B 22 through resistors
                      Inverted: pin LOW = colour ON

  What you should see
  -------------------
  1. At power-up the screen flashes red, green, blue, white, and the LED does the same colours.
  2. Then a test screen: each button lights a green box while held and counts presses.
  3. Turning the encoder changes the count (clockwise should go UP - if it goes down, swap CLK/DT).
  4. Pressing the encoder knob steps the LED through Off > Red > Green > Blue > White.
  Everything is also printed to Serial Monitor at 115200.

  Libraries: "Adafruit ST7735 and ST7789 Library" and "Adafruit GFX Library" (Library Manager).
*/

#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>

// ---------- LCD ----------
#define TFT_SCK  18
#define TFT_MOSI 23
#define TFT_RST  4
#define TFT_DC   2
#define TFT_CS   5
#define TFT_BL   21

#define TFT_WIDTH  240   // 2" ST7789 is 240x320. Change for other sizes (e.g. 240x240).
#define TFT_HEIGHT 320

Adafruit_ST7789 tft = Adafruit_ST7789(TFT_CS, TFT_DC, TFT_RST);

// ---------- Buttons (pull-down: HIGH = pressed) ----------
const uint8_t NUM_BTNS = 5;
const uint8_t BTN_PINS[NUM_BTNS] = {27, 32, 33, 19, 13};
const char*   BTN_NAMES[NUM_BTNS] = {"BTN 1", "BTN 2", "BTN 3", "BTN 4", "ARCADE"};

bool     btnPressed[NUM_BTNS]   = {false};
bool     btnLastRead[NUM_BTNS]  = {false};
uint32_t btnChangedAt[NUM_BTNS] = {0};
uint32_t btnCount[NUM_BTNS]     = {0};

// ---------- Encoder ----------
#define ENC_CLK 34
#define ENC_DT  35
#define ENC_SW  14   // pressed = LOW

volatile int32_t encRaw  = 0;  // counts every edge (usually 4 per click)
volatile uint8_t encPrev = 0;

bool     encSwPressed   = false;
bool     encSwLastRead  = false;
uint32_t encSwChangedAt = 0;
uint32_t encSwCount     = 0;

// ---------- RGB LED (common anode) ----------
#define LED_R 25
#define LED_G 26
#define LED_B 22

const uint8_t NUM_COLOURS = 5;
const char* COLOUR_NAMES[NUM_COLOURS] = {"Off", "Red", "Green", "Blue", "White"};
const uint8_t COLOURS[NUM_COLOURS][3] = {
  {0, 0, 0}, {255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}
};
uint8_t ledColour = 0;

const uint32_t DEBOUNCE_MS = 25;

// ---------- Layout (landscape 320 x 240) ----------
const int ROW_Y0   = 44;
const int ROW_STEP = 30;
const int BOX_X    = 130;
const int COUNT_X  = 190;

// =====================================================================

// Quadrature lookup: (previous state << 2 | current state) -> -1, 0 or +1
static const int8_t QEM[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};

void IRAM_ATTR encoderISR() {
  uint8_t cur = (digitalRead(ENC_CLK) << 1) | digitalRead(ENC_DT);
  encRaw += QEM[(encPrev << 2) | cur];
  encPrev = cur;
}

void setLed(uint8_t r, uint8_t g, uint8_t b) {
  // Common anode: invert the duty cycle
  analogWrite(LED_R, 255 - r);
  analogWrite(LED_G, 255 - g);
  analogWrite(LED_B, 255 - b);
}

void showLedColour(uint8_t i) {
  setLed(COLOURS[i][0], COLOURS[i][1], COLOURS[i][2]);
}

// ---------- Drawing ----------
void drawText(int x, int y, const char* s, uint16_t fg = ST77XX_WHITE, uint8_t size = 2) {
  tft.setTextSize(size);
  tft.setTextColor(fg, ST77XX_BLACK);  // background colour overwrites old text
  tft.setCursor(x, y);
  tft.print(s);
}

void drawButtonRow(uint8_t i) {
  int y = ROW_Y0 + i * ROW_STEP;
  uint16_t fill = btnPressed[i] ? ST77XX_GREEN : ST77XX_BLACK;
  tft.fillRect(BOX_X + 1, y - 2, 38, 20, fill);
  tft.drawRect(BOX_X, y - 3, 40, 22, ST77XX_WHITE);

  char buf[16];
  snprintf(buf, sizeof(buf), "x%-5lu", (unsigned long)btnCount[i]);
  drawText(COUNT_X, y, buf);
}

void drawEncoderRow() {
  int32_t raw;
  raw = encRaw;  // 32-bit read is atomic on ESP32
  char buf[32];
  snprintf(buf, sizeof(buf), "%-5ld raw:%-5ld", (long)(raw / 4), (long)raw);
  drawText(BOX_X, ROW_Y0 + 5 * ROW_STEP, buf);
}

void drawEncoderSwRow() {
  int y = ROW_Y0 + 6 * ROW_STEP;
  uint16_t fill = encSwPressed ? ST77XX_GREEN : ST77XX_BLACK;
  tft.fillRect(BOX_X + 1, y - 2, 38, 20, fill);
  tft.drawRect(BOX_X, y - 3, 40, 22, ST77XX_WHITE);

  char buf[16];
  snprintf(buf, sizeof(buf), "x%-5lu", (unsigned long)encSwCount);
  drawText(COUNT_X, y, buf);
}

void drawLedStatus() {
  char buf[20];
  snprintf(buf, sizeof(buf), "LED: %-5s", COLOUR_NAMES[ledColour]);
  drawText(176, 8, buf, ST77XX_CYAN);
}

void drawScreen() {
  tft.fillScreen(ST77XX_BLACK);
  drawText(8, 8, "HW TEST", ST77XX_YELLOW);
  tft.drawFastHLine(0, 32, 320, ST77XX_YELLOW);

  for (uint8_t i = 0; i < NUM_BTNS; i++) {
    drawText(8, ROW_Y0 + i * ROW_STEP, BTN_NAMES[i]);
    drawButtonRow(i);
  }
  drawText(8, ROW_Y0 + 5 * ROW_STEP, "ENCODER");
  drawEncoderRow();
  drawText(8, ROW_Y0 + 6 * ROW_STEP, "ENC PUSH");
  drawEncoderSwRow();
  drawLedStatus();
}

// ---------- Start-up colour test ----------
void startupColourTest() {
  const uint16_t screenCols[4] = {ST77XX_RED, ST77XX_GREEN, ST77XX_BLUE, ST77XX_WHITE};
  const uint8_t  ledCols[4]    = {1, 2, 3, 4};
  const char*    names[4]      = {"RED", "GREEN", "BLUE", "WHITE"};

  for (uint8_t i = 0; i < 4; i++) {
    tft.fillScreen(screenCols[i]);
    showLedColour(ledCols[i]);
    Serial.printf("Screen + LED: %s\n", names[i]);
    delay(600);
  }
  showLedColour(0);
}

// =====================================================================

void setup() {
  // LED off before anything else so it doesn't flash on at boot
  pinMode(LED_R, OUTPUT); digitalWrite(LED_R, HIGH);
  pinMode(LED_G, OUTPUT); digitalWrite(LED_G, HIGH);
  pinMode(LED_B, OUTPUT); digitalWrite(LED_B, HIGH);

  Serial.begin(115200);
  delay(200);
  Serial.println("\n=== Class Quiz hardware test ===");

  // Buttons: external pull-downs, so plain INPUT (NOT INPUT_PULLUP)
  for (uint8_t i = 0; i < NUM_BTNS; i++) {
    pinMode(BTN_PINS[i], INPUT);
    btnLastRead[i] = btnPressed[i] = (digitalRead(BTN_PINS[i]) == HIGH);
    if (btnPressed[i]) {
      Serial.printf("WARNING: %s (GPIO %d) reads pressed at start-up - check wiring\n",
                    BTN_NAMES[i], BTN_PINS[i]);
    }
  }

  // Encoder: 34/35 are input-only with no internal pull-ups
  pinMode(ENC_CLK, INPUT);
  pinMode(ENC_DT, INPUT);
  pinMode(ENC_SW, INPUT_PULLUP);
  encPrev = (digitalRead(ENC_CLK) << 1) | digitalRead(ENC_DT);
  attachInterrupt(digitalPinToInterrupt(ENC_CLK), encoderISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ENC_DT),  encoderISR, CHANGE);
  encSwLastRead = encSwPressed = (digitalRead(ENC_SW) == LOW);

  // LCD
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);              // backlight on
  SPI.begin(TFT_SCK, -1, TFT_MOSI, TFT_CS);
  tft.init(TFT_WIDTH, TFT_HEIGHT);
  tft.setRotation(1);                      // landscape. Try 3 if upside down.
  // tft.invertDisplay(false);             // uncomment if colours look inverted

  startupColourTest();
  drawScreen();
  Serial.println("Ready - press buttons, turn and push the encoder.");
}

void loop() {
  uint32_t now = millis();

  // ----- Buttons -----
  for (uint8_t i = 0; i < NUM_BTNS; i++) {
    bool reading = (digitalRead(BTN_PINS[i]) == HIGH);
    if (reading != btnLastRead[i]) {
      btnLastRead[i] = reading;
      btnChangedAt[i] = now;
    }
    if (reading != btnPressed[i] && now - btnChangedAt[i] >= DEBOUNCE_MS) {
      btnPressed[i] = reading;
      if (reading) btnCount[i]++;
      Serial.printf("%s (GPIO %d) %s  [%lu presses]\n", BTN_NAMES[i], BTN_PINS[i],
                    reading ? "PRESSED" : "released", (unsigned long)btnCount[i]);
      drawButtonRow(i);
    }
  }

  // ----- Encoder push -----
  bool swReading = (digitalRead(ENC_SW) == LOW);
  if (swReading != encSwLastRead) {
    encSwLastRead = swReading;
    encSwChangedAt = now;
  }
  if (swReading != encSwPressed && now - encSwChangedAt >= DEBOUNCE_MS) {
    encSwPressed = swReading;
    if (swReading) {
      encSwCount++;
      ledColour = (ledColour + 1) % NUM_COLOURS;
      showLedColour(ledColour);
      drawLedStatus();
      Serial.printf("Encoder push (GPIO %d) PRESSED  -> LED %s\n", ENC_SW, COLOUR_NAMES[ledColour]);
    }
    drawEncoderSwRow();
  }

  // ----- Encoder turn -----
  static int32_t lastShownRaw = 0;
  int32_t raw;
  raw = encRaw;  // 32-bit read is atomic on ESP32
  if (raw != lastShownRaw) {
    Serial.printf("Encoder: %ld clicks (raw %ld) %s\n", (long)(raw / 4), (long)raw,
                  raw > lastShownRaw ? "CW?" : "CCW?");
    lastShownRaw = raw;
    drawEncoderRow();
  }
}
