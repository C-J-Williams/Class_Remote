// Class Quiz - the master's class lists: up to 12 classes (e.g. "7B"), each
// with up to 40 student names (one per remote: proto::MAX_REMOTES). Saved in flash (Preferences), so they stay
// when the master is switched off. Edited on the "Names" web page.
//
// Names are short (to fit the screens) and plain letters: anything the
// remotes' font can't show (accents, emoji) is left out.

#pragma once
#include <stdint.h>

constexpr uint8_t NUM_CLASSES = 12;
constexpr uint8_t MAX_NAMES = 40;
constexpr uint8_t NAME_LEN = 10;        // characters (fits "Fred is guessing"); = proto::MAX_NAME_LEN
constexpr uint8_t CLASS_NAME_LEN = 8;

void classesBegin();                     // load from flash
const char* className(uint8_t c);        // "" = no name given
bool classUsed(uint8_t c);               // has a name or students
int firstFreeClass();                    // -1 = all 12 in use
void classDelete(uint8_t c);
uint8_t classSize(uint8_t c);
const char* studentName(uint8_t c, uint8_t i);

// Save one class: its name and its students, one per line. Returns how many
// names were kept.
uint8_t classSave(uint8_t c, const char* name, const char* lines);
