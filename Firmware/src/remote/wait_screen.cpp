#include "remote/wait_screen.h"

#include "common/display.h"

static constexpr uint16_t WAIT_BG = 0x0010;  // dark navy blue

static void enter(uint32_t) {
  lcd().fillRect(0, BODY_Y, SCREEN_W, BODY_END - BODY_Y, WAIT_BG);
  displayTextInBox(0, BODY_Y + 30, SCREEN_W, 50, "Please wait", ST77XX_WHITE, 4);
  displayTextInBox(0, BODY_Y + 100, SCREEN_W, 30, "Eyes on the teacher", COL_HINT, 2);
  displayFooter("Hold: menu");
}

const Screen waitScreen = {"WAIT", enter, nullptr, nullptr};
