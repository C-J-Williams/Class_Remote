#include "remote/group_screen.h"

#include "common/display.h"
#include "common/groups.h"
#include "remote/class_state.h"

static int drawnGroup = -1;

static void draw() {
  uint8_t g = classState.group;
  drawnGroup = g;
  const int h = BODY_END - BODY_Y;

  if (g == 0) {
    lcd().fillRect(0, BODY_Y, SCREEN_W, h, ST77XX_BLACK);
    displayTextInBox(0, BODY_Y, SCREEN_W, h, "No group yet", COL_HINT, 3);
    return;
  }

  const GroupInfo& gi = groupInfo(g);
  uint16_t fill = lcd().color565(gi.r, gi.g, gi.b);
  bool bright = (gi.r * 3 + gi.g * 6 + gi.b) / 10 > 100;
  uint16_t text = bright ? ST77XX_BLACK : ST77XX_WHITE;

  lcd().fillRect(0, BODY_Y, SCREEN_W, h, fill);
  char buf[12];
  snprintf(buf, sizeof(buf), "GROUP %u", g);
  displayTextInBox(0, BODY_Y + 16, SCREEN_W, 40, buf, text, 4);  // 24x32 px per character
  displayTextInBox(0, BODY_Y + 76, SCREEN_W, 60, gi.name, text, 6);  // 36x48 px per character
}

static void enter(uint32_t) {
  draw();
  displayFooter("Hold: menu");
}

static void update(uint32_t) {
  if (classState.group != drawnGroup) draw();  // master re-dealt while we're showing
}

const Screen groupScreen = {"MY GROUP", enter, nullptr, update};
