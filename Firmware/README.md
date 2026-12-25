# Firmware

One project makes two versions of the software:

| Version | Goes on | Buttons used |
|---|---|---|
| `remote` | Every student remote | Knob and arcade button |
| `master` | The teacher's unit | Knob, arcade button and buttons 1–4 |

The remotes talk straight to the master using ESP-NOW. They don't need the school Wi-Fi.

## What you need
- [Visual Studio Code](https://code.visualstudio.com/) with the **PlatformIO IDE** extension
- A USB **data** cable (some cables only charge)
- An ESP32-WROOM-32 wired as shown in the [pin-out](../Documentation/Pinout.md)

PlatformIO downloads the ESP32 tools and the two Adafruit screen libraries by itself.

## Set-up (once)
1. Download this repository and open the **`Firmware`** folder in VS Code.
2. In the `include` folder, copy `secrets.example.h` and name the copy **`secrets.h`**.
3. Open `secrets.h` and change the password. Use at least 8 characters.

The password is for the master's own small Wi-Fi network, which is only on while its **Names** screen is open. `secrets.h` stays on your computer: git is set to ignore it, so never upload it by hand.

## Upload
1. Plug in one board.
2. In PlatformIO's **Project Tasks**, open `remote` or `master` and click **Upload**.

Or from a terminal in this folder:

```
pio run -e remote -t upload
pio run -e master -t upload
```

Using the custom PCB? Turn its power switch **on** before uploading. If an upload won't start, hold **BOOT** while it says "Connecting...".

**Update every board together.** If a new version changes the radio messages, boards on different versions ignore each other.

## Testing a new board
`Hardware_Test/hw_test/hw_test.ino` checks the screen, buttons, knob and LED. Open it in the Arduino IDE with the *Adafruit ST7735 and ST7789 Library* and *Adafruit GFX Library* installed. The notes at the top say what you should see.

## Where things are
```
platformio.ini      build settings for both versions
include/            your private settings (secrets.h)
src/common/         shared: pins, screen, buttons, LED, radio, dice, menu
src/remote/         student remote
src/master/         teacher's master
Hardware_Test/      test sketch for new boards
```
- **Answer choices** (A–D, True/False and so on): `src/common/quiz_sets.h`
- **Radio messages:** `src/common/protocol.h`. Add 1 to `PROTOCOL_VERSION` if you change one.
