# Pin-out

Board: **ESP32-WROOM-32D** dev board. The master and the student remotes are wired **identically**,
except that the student remotes leave **buttons 1–4 unfitted**.

This file is taken from [`Firmware/src/common/pins.h`](../Firmware/src/common/pins.h), which the firmware uses. If the two ever differ,
`pins.h` is the one to trust.

## Every connection

| Part | Part pin | ESP32 GPIO | Pin mode in firmware | Notes |
|---|---|---|---|---|
| **2" ST7789 LCD** (240x320, SPI) | VCC | 3.3 V | – | |
| | GND | GND | – | |
| | SCL / SCK | **18** | SPI clock | |
| | SDA / MOSI | **23** | SPI data | |
| | RES / RST | **4** | output | |
| | DC | **2** | output | Strapping pin: connect nothing else to it |
| | CS | **5** | output | Strapping pin: connect nothing else to it |
| | BL / BLK | **21** | output, HIGH = on | Backlight |
| **Arcade button** | one side | **13** | `INPUT`, HIGH = pressed | Pull-down resistor from GPIO to GND |
| | other side | 3.3 V | – | |
| **Button 1** *(master only)* | | **27** | `INPUT`, HIGH = pressed | Pull-down to GND; other side to 3.3 V |
| **Button 2** *(master only)* | | **32** | `INPUT`, HIGH = pressed | Same |
| **Button 3** *(master only)* | | **33** | `INPUT`, HIGH = pressed | Same |
| **Button 4** *(master only)* | | **19** | `INPUT`, HIGH = pressed | Same |
| **Rotary encoder** | CLK (A) | **34** | input | Input-only pin, has no internal pull-up: needs a 10k pull-up to 3.3 V (on the module or added) |
| | DT (B) | **35** | input | Same as CLK |
| | SW (push) | **14** | `INPUT_PULLUP`, LOW = pressed | Switch goes to GND |
| | + / VCC | 3.3 V | – | Powers the module's pull-ups. **3.3 V, not 5 V**: pins 34/35 are not 5 V-safe |
| | GND | GND | – | |
| **RGB LED** (common anode) | common (+, longest leg) | 3.3 V | – | |
| | Red | **25** | PWM, `255 - level` | Through a series resistor |
| | Green | **26** | PWM | Through a series resistor |
| | Blue | **22** | PWM | Through a series resistor |

## By GPIO number

| GPIO | Used for | | GPIO | Used for |
|---|---|---|---|---|
| 0 | – (strapping, BOOT button) | | 21 | LCD backlight |
| 2 | LCD DC (strapping) | | 22 | LED blue |
| 4 | LCD RST | | 23 | LCD MOSI |
| 5 | LCD CS (strapping) | | 25 | LED red |
| 12 | – keep free (strapping) | | 26 | LED green |
| 13 | Arcade button | | 27 | Button 1 (master) |
| 14 | Encoder push | | 32 | Button 2 (master) |
| 15 | – keep free (strapping) | | 33 | Button 3 (master) |
| 16 | **spare** | | 34 | Encoder CLK (input only) |
| 17 | **spare** | | 35 | Encoder DT (input only) |
| 18 | LCD SCK | | 36 | **spare** (input only) |
| 19 | Button 4 (master) | | 39 | **spare** (input only) |

GPIO 6–11 are wired to the module's flash chip. Never use them.

## Rules that keep it booting and reading correctly
- **Buttons are pull-down.** Pressed = HIGH. Never set `INPUT_PULLUP` on a button pin.
  The encoder's push switch is the exception: it goes to GND and uses `INPUT_PULLUP`.
- **Strapping pins 0, 2, 5, 12, 15:** nothing may hold these high or low at power-up, or the board
  won't boot or upload. GPIO 12 is why the old PCB's encoder had to be unplugged to upload.
- **Pins 34–39 are input only** and have no internal pull-ups.
- **The LED is common anode:** a pin at 0 V turns its colour on, so the firmware writes `255 - level`.
- **Everything runs on 3.3 V.** No ESP32 pin is 5 V-tolerant.

## Resistor values
- **Button pull-downs:** 10k from the GPIO to GND.
- **RGB LED:** 150 Ω in series with each colour.
- **Encoder:** if your module has no pull-ups fitted, add 10k from CLK and DT to 3.3 V.
