// Class Quiz - master's "Names" screen: edit the class lists in a browser.
//
// While this screen is open the master makes its own Wi-Fi network
// (NAMES_WIFI_SSID / NAMES_WIFI_PASSWORD in include/secrets.h) on the same
// channel as the remotes, so they stay connected. Join it on a phone or
// laptop and open http://192.168.4.1 . Leaving the screen turns it off again:
// it's never on during class.

#pragma once
#include <stdint.h>
#include "common/ui.h"

extern const Screen namesScreen;

void namesUpdate(uint32_t now);  // every loop(): serves the page; stops Wi-Fi when left
