#include "common/menu.h"

#include "common/display.h"

static const MenuItem* items = nullptr;
static uint8_t itemCount = 0;
static uint8_t selected = 0;
static uint8_t firstShown = 0;  // scrolls when there are more items than fit

static constexpr int ROW_Y0   = BODY_Y + 10;
static constexpr int ROW_H    = 36;
static constexpr int MAX_ROWS = 4;  // rows that fit above the hint line
static constexpr uint8_t TEXT_SIZE = 3;  // 18x24 px per character

void menuSetItems(const MenuItem* list, uint8_t count) {
  items = list;
  itemCount = count;
  selected = 0;
  firstShown = 0;
}

// Scroll column on the right, only when there are more items than fit:
// a white arrow means "more this way", plus a bar showing where you are.
static constexpr int SCROLL_X = MENU_SCROLL_X;  // rows stop here when scrolling
static_assert(MENU_SCROLL_X == SCREEN_W - 26, "screen width changed");
static constexpr int ARROW_W  = 18;
static constexpr int ARROW_H  = 12;

void menuDrawScroll(int top, int bottom, uint8_t first, uint8_t rows, uint8_t count) {
  Adafruit_ST7789& tft = lcd();
  int cx = SCROLL_X + 13;
  tft.fillRect(SCROLL_X, top, SCREEN_W - SCROLL_X, bottom - top, ST77XX_BLACK);

  bool moreUp = first > 0;
  bool moreDown = first + rows < count;
  tft.fillTriangle(cx, top, cx - ARROW_W / 2, top + ARROW_H, cx + ARROW_W / 2, top + ARROW_H,
                   moreUp ? ST77XX_WHITE : COL_DARK_GREY);
  tft.fillTriangle(cx, bottom, cx - ARROW_W / 2, bottom - ARROW_H, cx + ARROW_W / 2,
                   bottom - ARROW_H, moreDown ? ST77XX_WHITE : COL_DARK_GREY);

  // position bar between the arrows
  int trackY = top + ARROW_H + 6, trackH = (bottom - ARROW_H - 6) - trackY;
  tft.fillRect(cx - 2, trackY, 4, trackH, COL_DARK_GREY);
  int thumbH = trackH * rows / count;
  int thumbY = trackY + trackH * first / count;
  tft.fillRect(cx - 2, thumbY, 4, thumbH, COL_HINT);
}

static void drawScroll() {
  menuDrawScroll(ROW_Y0, ROW_Y0 + MAX_ROWS * ROW_H - 4, firstShown, MAX_ROWS, itemCount);
}

static void drawRows() {
  bool scrolls = itemCount > MAX_ROWS;
  int rowW = scrolls ? SCROLL_X - 4 : SCREEN_W;
  for (uint8_t row = 0; row < MAX_ROWS; row++) {
    int y = ROW_Y0 + row * ROW_H;
    uint8_t i = firstShown + row;
    bool sel = (i == selected);
    uint16_t bg = sel ? ST77XX_CYAN : ST77XX_BLACK;
    lcd().fillRect(0, y, rowW, ROW_H - 4, bg);
    if (i < itemCount) {
      displayText(16, y + 4, items[i].label, sel ? ST77XX_BLACK : ST77XX_WHITE, TEXT_SIZE, bg);
    }
  }
  if (scrolls) drawScroll();
}

static void enter(uint32_t) {
  drawRows();
#ifdef HAS_TEACHER_BUTTONS
  displayFooter("Click: open  4: wait");  // master: BTN 4 sends the class to wait
#else
  displayFooter("Turn: choose  Click: open");
#endif
}

static void event(const InputEvent& ev, uint32_t now) {
  if (itemCount == 0) return;
  switch (ev.type) {
    // Stops at the top and bottom (the arrows show there's more).
    case EventType::ENC_LEFT:
      if (selected == 0) return;
      selected--;
      break;
    case EventType::ENC_RIGHT:
      if (selected + 1 >= itemCount) return;
      selected++;
      break;
    case EventType::ENC_CLICK:
      uiShow(items[selected].screen, now);
      return;
    case EventType::BTN_PRESS:
      if (ev.button == BTN_ARCADE) uiShow(items[selected].screen, now);
      return;
    default:
      return;
  }
  // Keep the selected row on screen
  if (selected < firstShown) firstShown = selected;
  if (selected >= firstShown + MAX_ROWS) firstShown = selected - MAX_ROWS + 1;
  drawRows();
}

const Screen menuScreen = {"MENU", enter, event, nullptr};
