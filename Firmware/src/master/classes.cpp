#include "master/classes.h"

#include <Arduino.h>
#include <Preferences.h>  // part of the ESP32 Arduino core (flash storage)

static Preferences prefs;
static char classNames[NUM_CLASSES][CLASS_NAME_LEN + 1];
static char names[NUM_CLASSES][MAX_NAMES][NAME_LEN + 1];
static uint8_t sizes[NUM_CLASSES];

// Keep only what the screens can show: printable ASCII, trimmed, cut to `len`
static void cleanCopy(char* out, const char* in, size_t inLen, uint8_t len) {
  size_t n = 0;
  for (size_t i = 0; i < inLen && n < len; i++) {
    unsigned char ch = in[i];
    if (ch < 32 || ch > 126) continue;     // accents, emoji, tabs: left out
    if (ch == ' ' && n == 0) continue;      // no leading spaces
    out[n++] = ch;
  }
  while (n && out[n - 1] == ' ') n--;       // no trailing spaces
  out[n] = '\0';
}

static void parse(uint8_t c, const char* lines) {
  sizes[c] = 0;
  const char* p = lines;
  while (*p && sizes[c] < MAX_NAMES) {
    const char* end = strchr(p, '\n');
    size_t len = end ? (size_t)(end - p) : strlen(p);
    cleanCopy(names[c][sizes[c]], p, len, NAME_LEN);
    if (names[c][sizes[c]][0]) sizes[c]++;  // skip blank lines
    if (!end) break;
    p = end + 1;
  }
}

static void key(char* buf, char kind, uint8_t c) { snprintf(buf, 4, "%c%u", kind, c); }

void classesBegin() {
  prefs.begin("classlists", false);
  for (uint8_t c = 0; c < NUM_CLASSES; c++) {
    char k[4];
    key(k, 'c', c);
    String n = prefs.getString(k, "");
    cleanCopy(classNames[c], n.c_str(), n.length(), CLASS_NAME_LEN);
    key(k, 'n', c);
    String list = prefs.getString(k, "");
    parse(c, list.c_str());
  }
}

const char* className(uint8_t c) { return c < NUM_CLASSES ? classNames[c] : ""; }
bool classUsed(uint8_t c) { return c < NUM_CLASSES && (classNames[c][0] || sizes[c]); }

int firstFreeClass() {
  for (uint8_t c = 0; c < NUM_CLASSES; c++)
    if (!classUsed(c)) return c;
  return -1;
}

void classDelete(uint8_t c) {
  if (c >= NUM_CLASSES) return;
  classNames[c][0] = '\0';
  sizes[c] = 0;
  char k[4];
  key(k, 'c', c);
  prefs.remove(k);
  key(k, 'n', c);
  prefs.remove(k);
  Serial.printf("classes: deleted %u\n", c + 1);
}
uint8_t classSize(uint8_t c) { return c < NUM_CLASSES ? sizes[c] : 0; }
const char* studentName(uint8_t c, uint8_t i) {
  return (c < NUM_CLASSES && i < sizes[c]) ? names[c][i] : "";
}

uint8_t classSave(uint8_t c, const char* name, const char* lines) {
  if (c >= NUM_CLASSES) return 0;
  cleanCopy(classNames[c], name, strlen(name), CLASS_NAME_LEN);
  parse(c, lines);
  // Store the cleaned names, one per line
  String list;
  for (uint8_t i = 0; i < sizes[c]; i++) {
    if (i) list += '\n';
    list += names[c][i];
  }
  char k[4];
  key(k, 'c', c);
  prefs.putString(k, classNames[c]);
  key(k, 'n', c);
  prefs.putString(k, list);
  Serial.printf("classes: saved %u \"%s\", %u names\n", c + 1, classNames[c], sizes[c]);
  return sizes[c];
}
