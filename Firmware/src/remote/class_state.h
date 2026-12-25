// Class Quiz - what the master has told this remote, reported back in every
// PONG so the master can resend anything that was missed.

#pragma once
#include <stdint.h>

struct ClassState {
  uint8_t r, g, b;       // class colour from the last SET_COLOUR (the LED's normal colour)
  uint16_t screenCmdNo;  // last SET_SCREEN obeyed (0 = none)
  uint16_t dealNo;       // last GROUPS deal received (0 = none)
  uint8_t group;         // our group in that deal (0 = none)
  uint16_t pickNo;       // last pick RESULT received (0 = none)
  uint16_t qNo;          // last QUESTION received (0 = none)
  uint8_t qStep;         // its step (changes when it closes, is revealed, undone)
  uint16_t answer;       // our locked-in answer to it (proto::NO_ANSWER = none)
  uint16_t scoresNo;     // last SCORES received (0 = none)
  uint16_t lightsNo;     // last LIGHTS round received (0 = none)
  uint8_t light;         // our traffic light in that round (proto::LIGHT_NONE = not set)
  uint8_t helpWant;      // 1 = in the help queue (or asking)
  uint8_t helpReq;       // our latest help request number (0 = never asked)
  uint16_t helpQueueNo;  // last HELP_QUEUE received (0 = none)
  uint16_t namesNo;      // the NAMES list we have every page of (0 = none)
  uint16_t claimsNo;     // last CLAIMS received for it (0 = none)
};

extern ClassState classState;
