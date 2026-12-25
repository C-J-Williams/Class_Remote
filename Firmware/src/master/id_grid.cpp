#include "master/id_grid.h"

#include "common/display.h"
#include "common/protocol.h"

// 8 columns x 5 rows = IDs 1..40, between the status line and the hint line
static constexpr int GRID_COLS = 8;
static constexpr int GRID_X0   = 6;
static constexpr int GRID_Y0   = 64;
static constexpr int CELL_W    = 36;
static constexpr int CELL_H    = 26;
static constexpr int STEP_X    = 39;
static constexpr int STEP_Y    = 30;  // 5 rows end at y 210, above the hint line

struct DrawnCell {
  bool valid;
  GridCell cell;
};
static DrawnCell drawn[proto::MAX_REMOTES + 1];

uint16_t gridColour(uint8_t r, uint8_t g, uint8_t b) { return lcd().color565(r, g, b); }

// Bright fills get a black number, dark fills a white one.
static bool isBright(uint16_t c) {
  int r = (c >> 11) << 3, g = ((c >> 5) & 0x3F) << 2, b = (c & 0x1F) << 3;
  return (r * 3 + g * 6 + b) / 10 > 100;
}

static void drawCell(uint8_t id, const GridCell& c) {
  int x = GRID_X0 + ((id - 1) % GRID_COLS) * STEP_X;
  int y = GRID_Y0 + ((id - 1) / GRID_COLS) * STEP_Y;

  uint16_t outline, text;
  switch (c.state) {
    case RemoteState::ONLINE:  outline = ST77XX_WHITE;  text = isBright(c.fill) ? ST77XX_BLACK : ST77XX_WHITE; break;
    case RemoteState::OFFLINE: outline = ST77XX_ORANGE; text = ST77XX_ORANGE; break;
    default:                   outline = COL_DARK_GREY; text = COL_DARK_GREY; break;
  }

  lcd().fillRect(x, y, CELL_W, CELL_H, c.fill);
  lcd().drawRect(x, y, CELL_W, CELL_H, outline);
  char buf[4];
  snprintf(buf, sizeof(buf), "%u", id);
  displayTextInBox(x, y, CELL_W, CELL_H, buf, text, 2);
}

void gridReset() {
  for (auto& d : drawn) d.valid = false;
}

void gridUpdate(GridCell (*cellFor)(uint8_t id)) {
  for (uint8_t id = 1; id <= proto::MAX_REMOTES; id++) {
    GridCell c = cellFor(id);
    DrawnCell& d = drawn[id];
    if (d.valid && d.cell.state == c.state && d.cell.fill == c.fill) continue;
    drawCell(id, c);
    d = {true, c};
  }
}
