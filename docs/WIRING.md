# Wiring

How to connect load cells, LEDs, sound, a button and an LCD to the board, what the firmware assumes about each of them, and how to size the 5 V supply. The pin numbers below are the defaults of the board profile; [BOARDS.md](BOARDS.md) has the board-by-board details.

> [!NOTE]
> Version 3 has not yet been run on a physical sculpture. The wiring here is what the drivers and example sketches expect; [BRINGUP.md](BRINGUP.md) is the procedure for checking it on real hardware one subsystem at a time.

## Default pins

The examples take every pin from [`BoardProfile.h`](../src/itruss/boards/BoardProfile.h), so one sketch builds for every board. The library itself does not depend on these values: in your own sketch you can use any pins.

| Board family | `ITRUSS_PIN_PIXELS` | `ITRUSS_PIN_BUZZER` | `ITRUSS_PIN_BUTTON` | `ITRUSS_PIN_HX_CLOCK` | `ITRUSS_PIN_HX_DATA` | `ITRUSS_LOGIC_3V3` | `ITRUSS_BOARD_BIG` |
|---|---|---|---|---|---|---|---|
| Uno, Nano, Leonardo (AVR) | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 0 | 0 |
| Mega 2560 | 6 | 9 | 7 | 22 | 23, 24, 25, 26, 27, 28 | 0 | 1 |
| Nano Every (megaAVR) | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 0 | 1 |
| Uno R4 (Renesas) | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 0 | 1 |
| SAMD21 (Zero, MKR, Nano 33 IoT) | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 1 | 1 |
| Teensy | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 1 | 1 |
| STM32 | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 1 | 1 |
| ESP32 | 16 | 25 | 27 | 18 | 19, 23, 32, 33, 26, 14 | 1 | 1 |
| ESP32-S3 | 4 | 5 | 6 | 7 | 15, 16, 17, 18, 10, 11 | 1 | 1 |
| ESP32-C3 | 10 | 3 | 9 (the BOOT button on most dev boards) | 4 | 5, 6, 7, 0, 1, 2 | 1 | 1 |
| ESP8266 | 14 (D5) | 12 (D6) | 0 (D3, the FLASH button) | 5 (D1) | 4 (D2), 13 (D7), 16 (D0) | 1 | 1 |
| RP2040 | 16 | 17 | 18 | 2 | 3, 4, 5, 6, 7, 8 | 1 | 1 |
| any other Arduino core | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 0 | 1 |

Numbers are Arduino pin numbers as the core defines them (GPIO numbers on ESP32, ESP8266 and RP2040).

`ITRUSS_PIN_HX_DATA` is a list: entry *n* is the DOUT pin of load cell *n* + 1. Six entries are provided, so the default pins take up to six cells. The ESP8266 has only three usable entries; the profile pads its list with repeats of pin 16 and sets `ITRUSS_DEFAULT_HX_MAX` to 3. Do not connect more than three cells to an ESP8266 with the default pins.

`ITRUSS_LOGIC_3V3` and `ITRUSS_BOARD_BIG` describe the board; they are not pins. `ITRUSS_LOGIC_3V3` is 1 on 3.3 V boards (see [3.3 V boards](#33-v-boards)). `ITRUSS_BOARD_BIG` is 1 on boards with enough RAM for the 23-member bridge (it is 0 only in the generic AVR branch: Uno, Nano, Leonardo); what it switches is explained in [BOARDS.md](BOARDS.md).

The profile's stated aim is to avoid serial pins 0 and 1 on classic Arduinos, boot-strapping and input-only pins on the ESP32, and the default I2C pins, so that an I2C LCD can be added later. Check against your board's pinout before relying on that: on the Leonardo and Micro the default HX711 pins D2 and D3 are the I2C pins (see [BOARDS.md](BOARDS.md)).

### Changing a pin

Define the macro before including the library. Every `ITRUSS_PIN_*` macro is only set by the profile if it is not already defined:

```cpp
#define ITRUSS_PIN_PIXELS 5
#define ITRUSS_PIN_HX_DATA {8, 9, 10, 11, 12, 13}
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>
```

`ITRUSS_PIN_HX_DATA` must stay a brace list, because the examples use it as `const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;`. Override the `ITRUSS_PIN_*` names, not the `ITRUSS_DEFAULT_*` ones: the defaults are defined unconditionally for each board family.

In your own sketch you can skip the macros and pass pin numbers to the constructors directly, as [`Legacy2021Hardware`](../examples/Legacy2021Hardware/Legacy2021Hardware.ino) does.

## Load cells and HX711 amplifiers

Each load cell has its own HX711 amplifier board. The four bridge wires of the cell go to the amplifier's input; the amplifier connects to the board with power, ground, a clock line (SCK, called PD_SCK in the datasheet) and a data line (DOUT).

The driver is [`Hx711Bank`](../src/itruss/drivers/Hx711Bank.h); [`LoadCellArray<Count>`](../src/itruss/drivers/LoadCellArray.h) wraps it with calibration and taring. It supports two wirings.

### One shared clock (recommended)

All amplifiers share one clock pin and each has its own data pin: *N* cells need *N* + 1 pins instead of 2*N*. Every example with load cells except `Legacy2021Hardware` is wired this way (`SimulatedDemo` has no load cells).

```text
                 +-----------+
  board 5 V  ----| VCC       |      (on a 3.3 V board: its 3.3 V pin, see below)
  board GND  ----| GND       |
  HX_CLOCK  --+--| SCK       |  HX711, cell 1  ---- load cell 1
  HX_DATA[0] -|--| DT / DOUT |
              |  +-----------+
              |  +-----------+
              +--| SCK       |  HX711, cell 2  ---- load cell 2
  HX_DATA[1] -|--| DT / DOUT |
              |  +-----------+
              |  +-----------+
              +--| SCK       |  HX711, cell 3  ---- load cell 3
  HX_DATA[2] ----| DT / DOUT |
                 +-----------+
       (VCC and GND of every amplifier go to the same supply)
```

On an Uno: SCK of every amplifier to D2, DOUT to D3, D4 and D5.

```cpp
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
itruss::ArduinoHal hal;
itruss::LoadCellArray<3> cells(hal, ITRUSS_PIN_HX_CLOCK, kHxData);  // one shared clock
```

Amplifiers on a shared clock are clocked out together, which also keeps their conversions in step. The driver waits until every amplifier on that clock that is still answering has a conversion ready, then reads them all in one pass. An amplifier that has stopped answering does not hold up the others.

### One clock per amplifier

Each amplifier has its own clock and data pin, as on the 2021 build:

```cpp
const uint8_t kHxClock[3] = {8, 10, 13};
const uint8_t kHxData[3] = {9, 11, 12};
itruss::LoadCellArray<3> cells(hal, kHxClock, kHxData);  // one clock pin per amplifier
```

The driver groups channels by clock pin, so a clock list with repeated entries (for example two groups of three amplifiers on two clocks) also works.

### What the driver does and assumes

| Item | Behaviour | Source |
|---|---|---|
| Gain | `cells.begin(millis())` selects channel A, gain 128. `cells.begin(millis(), 64)` selects channel A, gain 64; `32` selects channel B, gain 32. Any other value means 128. | `LoadCellArrayBase::begin`, `Hx711Bank::begin` |
| Pull-up | The data pins are configured with the internal pull-up, so an unplugged amplifier reads as "never ready" instead of as noise. | `Hx711Bank::begin` |
| Timeout | A channel that delivers nothing for 600 ms is reported as timed out and its cell marked missing; the rest of the sculpture keeps running. Change it with `cells.bank().setTimeoutMs(1000);` | `Hx711Bank::setTimeoutMs` |
| Blocking | None. `poll()` returns immediately whether or not data is ready. | `Hx711Bank::poll` |
| Clocking | 24 pulses shift out the result, then 1, 2 or 3 more select the gain for the next conversion. Each pulse is 1 microsecond high inside a critical section (interrupts off), then 1 microsecond low. | `Hx711Bank::pulse`, `readGroup` |
| Power-down safety | The HX711 powers down if the clock stays high for more than 60 microseconds. Because interrupts are off only during the 1 microsecond high time, an interrupt cannot stretch a pulse that far. | `Hx711Bank.h` |
| Sampling | Data is read after the falling clock edge, where the datasheet says it is stable until the next rising edge. The high time therefore does not grow with the number of amplifiers on a clock. | `Hx711Bank.h` |
| Sleep | `cells.bank().powerDown()` holds every clock high (about 1 microamp per chip); `cells.bank().powerUp(millis())` wakes them. | `Hx711Bank::powerDown`, `powerUp` |

The HX711 converts at 10 or 80 samples per second, depending on how the amplifier board sets its RATE pin. Both work; the [`SelfTest`](../examples/SelfTest/SelfTest.ino) sketch reports which one you have.

The code sets no limit on cable length and does nothing to compensate for long cables either; the timing above is fixed. If a long run gives trouble, [`SelfTest`](../examples/SelfTest/SelfTest.ino) shows the sample rate and noise of each cell, which is the first thing to look at (see [TROUBLESHOOTING.md](TROUBLESHOOTING.md)).

Which way round a cell is mounted decides the sign of its reading. Tension must read positive; the [calibration](CALIBRATION.md) step takes care of the sign.

## Addressable LED strip

WS2812B (or SK6812) strips are driven through the Adafruit NeoPixel library, wrapped in `NeoPixelSink`:

```cpp
Adafruit_NeoPixel strip(kMembers * kPixelsPerMember, ITRUSS_PIN_PIXELS, NEO_GRB + NEO_KHZ800);
itruss::NeoPixelSink<Adafruit_NeoPixel> pixels(strip);

void setup() {
  strip.begin();
  strip.show();
  // ...
  sculpture.attachPixels(&pixels);
  sculpture.lights().mapEvenly(kMembers, kPixelsPerMember);
}
```

```text
   5 V supply (+) ---------+----------------------------+----------- ...  (inject again
                           |                            |                  on long runs)
                       +---+----+---+----+---+     +----+---+----+
   board pin  ---------| DIN  pixel 0 ... pixel n | ... | pixel m      |
   (ITRUSS_PIN_PIXELS) +---+----+---+----+---+     +----+---+----+
                           |                            |
   5 V supply (-) ---------+----------------------------+----------- ...
                           |
   board GND --------------+       (common ground between supply and board)
```

- **Data pin**: `ITRUSS_PIN_PIXELS` (D6 on an Uno, GPIO16 on an ESP32, GP16 on a Pico).
- **Colour order**: every example uses `NEO_GRB + NEO_KHZ800`, the order of WS2812B strips. If red and green come out swapped, change `NEO_GRB` in the sketch; the first test of `SelfTest` shows this immediately.
- **RGBW strips**: pass the bytes per pixel, `itruss::NeoPixelSink<Adafruit_NeoPixel> pixels(strip, 4);`, so the current limiter scales all four bytes.
- **Brightness**: leave the strip's own `setBrightness()` alone. `LightConfig::brightness` (0 to 255) does that job, and the current limiter takes it into account.
- **Ground**: the board and the LED supply must share ground.

### Laying the strip

`mapEvenly(memberCount, pixelsPerMember)` gives member 0 the first `pixelsPerMember` pixels, member 1 the next, and so on. Each run counts from the member's first joint towards its second. To lay a run the other way, map it with `mapMember(member, first, count, true)`, as [`TwoCellTriangle`](../examples/TwoCellTriangle/TwoCellTriangle.ino) does for the left rafter:

```cpp
sculpture.lights().mapMember(0, 0 * kPixelsPerMember, kPixelsPerMember);
sculpture.lights().mapMember(1, 1 * kPixelsPerMember, kPixelsPerMember);
sculpture.lights().mapMember(2, 2 * kPixelsPerMember, kPixelsPerMember, true);
```

For the triangle (`presets::equilateralTriangle`, joints A = 0, B = 1, C = 2) the members are 0 = A-B, 1 = B-C, 2 = A-C. A strip laid A to B to C and back to A therefore needs member 2 reversed in model mode. In direct mode ([`ClassicTriangle`](../examples/ClassicTriangle/ClassicTriangle.ino), [`Minimal`](../examples/Minimal/Minimal.ino)) member *n* is simply load cell *n* + 1 and there is no joint order, so `mapEvenly` is all that is needed.

### Routing for the Pratt bridge

[`PrattBridge`](../examples/PrattBridge/PrattBridge.ino) uses `mapEvenly(23, 10)`: 230 pixels, 10 per member, in the member order of `presets::pratt(sculpture.truss(), 6, ...)`. The strip is cut into 23 pieces of 10, joined by a data wire from the end of one piece to the start of the next, and each piece runs from the first joint to the second listed here:

```text
        7 ------- 8 ------- 9 ------ 10 ------ 11          top joints
       /|  \      |  \   /  |  \   /  |      / | \
      / |    \    |    X    |    X    |    /   |  \
    0 - 1 ------- 2 ------- 3 ------- 4 ------- 5 - 6       bottom joints
```

| Pixels | Members | Runs (first joint to second) |
|---|---|---|
| 0-59 | 0-5, bottom chord | 0-1, 1-2, 2-3, 3-4, 4-5, 5-6 |
| 60-99 | 6-9, top chord | 7-8, 8-9, 9-10, 10-11 |
| 100-119 | 10-11, end posts | 0-7, 6-11 |
| 120-169 | 12-16, verticals | 1-7, 2-8, 3-9, 4-10, 5-11 |
| 170-209 | 17-20, diagonals | 7-2, 8-3, 3-10, 4-11 |
| 210-229 | 21-22, cross braces | 2-9, 9-4 |

This order comes from [`Presets.cpp`](../src/itruss/core/Presets.cpp). If your physical routing is different, replace `mapEvenly` with one `mapMember` call per member.

### 3.3 V boards

The firmware does nothing about logic levels; `ITRUSS_LOGIC_3V3` is set by the profile for information only and is not used by any code. On boards where it is 1 (ESP32, ESP8266, RP2040, SAMD21, Teensy, STM32), keep two things in mind:

- **LED data**: a WS2812B strip powered from 5 V may not read a 3.3 V data signal reliably. Put a level shifter in the data line, for example a 74AHCT-family buffer powered from 5 V.
- **HX711**: power the amplifier boards from the board's 3.3 V pin, so that DOUT never rises above what the board's input pins accept.

## Power

### Budgeting the 5 V supply

A WS2812B pixel draws about 20 mA per colour channel at full duty, so 60 mA at full white. The firmware uses the same figure: `LightConfig::milliampsPerChannel` defaults to 20.

| Sketch | Pixels | Worst case at full white | `maxMilliamps` in the sketch |
|---|---|---|---|
| `Minimal`, `ClassicTriangle`, `TwoCellTriangle` | 36 | 2160 mA | 1500 |
| `SimulatedDemo`, small boards | 36 | 2160 mA | 800 |
| `SimulatedDemo`, big boards | 184 | 11040 mA | 800 |
| `PrattBridge` | 230 | 13800 mA | 6000 |

Add the board, the amplifiers and the sound module to the LED budget when choosing the supply. Never power more than a handful of LEDs from the board's own 5 V pin.

### What `maxMilliamps` does

`sculpture.lights().config().maxMilliamps` is a current budget for the whole strip, in milliamps; 0 (the default in `LightConfig`) means no limit. For every frame the light engine estimates the current as

```text
  estimate = (sum of all channel values, 0..255 each) × milliampsPerChannel / 255  +  1 mA per pixel
```

after brightness and gamma have been applied. If the estimate is over budget, the whole frame is scaled down to fit before it is sent, so a full-white flash cannot brown out the supply. The estimate of the last frame is available as `sculpture.lights().lastMilliamps()`.

Set `maxMilliamps` to what the supply can spare for the LEDs, not to its rating. It can also be changed from the [serial console](SERIAL_CONSOLE.md) with `power <mA>` and stored with `save`.

> [!WARNING]
> Stored settings replace the budget set in the sketch. `settings.load()` restores the budget saved by the last `save`, and the [`Calibration`](../examples/Calibration/Calibration.ino) sketch saves a budget of 0, which means no limit. If you calibrate an Uno with `Calibration` and then run `ClassicTriangle` (which has no console on an Uno), its 1500 mA limit is gone. Either set `maxMilliamps` again after `settings.load(...)` in your sketch, or size the supply and wiring for the full-white current in the table above.

### Feeding long strips

A thin strip loses voltage along its length, and pixels far from the feed go dim and change colour. Feed 5 V and ground in at both ends of a long strip and at intervals along it, from the same supply, and fuse each feed for the current it carries. The limiter caps the average current but does not replace correct wire sizes.

## Plain LEDs

The 2020 and 2021 builds used individual LEDs on their own pins. [`Pixels.h`](../src/itruss/arduino/Pixels.h) drives those with `DiscreteLeds<Count>`, where every "pixel" is one member with up to three LEDs:

```cpp
const itruss::LedPins kLeds[3] = {{30, 31, 32}, {33, 34, 35}, {36, 37, 38}};  // red, green, blue
itruss::DiscreteLeds<3> leds(kLeds);           // second argument true: LEDs light when the pin is LOW

void setup() {
  leds.begin();
  sculpture.attachPixels(&leds);
  sculpture.lights().mapEvenly(3, 1);                       // one "pixel" per member
  sculpture.lights().setPalette((uint8_t)itruss::kPaletteClassic);  // red = tension, green = compression
}

void loop() {
  sculpture.update(millis());
  leds.service();                              // software dimming for pins without PWM
}
```

- `LedPins` is `{red, green, blue}`. Use `itruss::kNone` for a colour that is not fitted, for example `{30, 31, itruss::kNone}` for red/green only.
- Wire each LED from its pin through a series resistor to ground (or, with `activeLow` set to `true`, from the supply to the pin).
- Pins with hardware PWM are dimmed with `analogWrite()`. Pins without it (30 to 38 on a Mega, which the 2021 build used) are dimmed in software by `service()`, which must then be called on every pass of `loop()`. Software dimming is flicker-free at medium and high brightness and shimmers at very low brightness; prefer PWM pins.
- `DiscreteLedSink::softwareDimmed(pin)` tells you whether a pin will be dimmed in software.

## Buzzer

A piezo buzzer, or a small speaker behind a transistor, on one pin driven by `tone()`:

```text
  ITRUSS_PIN_BUZZER ---- piezo (+)
  GND --------------- piezo (-)
```

```cpp
itruss::BuzzerAudio buzzer(ITRUSS_PIN_BUZZER);
sculpture.attachAudio(&buzzer);
```

`BuzzerAudio` plays a short square-wave rendition of every sound. If you only need the pin as a `ToneOutput` (for example to build your own sequencer), `itruss::TonePin` is the bare wrapper. The sounds and when they play are in [BEHAVIOUR.md](BEHAVIOUR.md#sound).

## DFPlayer Mini

For the recorded sample pack instead of the buzzer. The driver is [`DfPlayer`](../src/itruss/drivers/DfPlayer.h); [`PrattBridge`](../examples/PrattBridge/PrattBridge.ino) shows it behind the `USE_DFPLAYER` switch.

```text
  board TX (of DFPLAYER_PORT) ----[ 1 kOhm ]---- DFPlayer RX
  board GND --------------------------------- DFPlayer GND
                                               DFPlayer SPK1, SPK2 ---- speaker
```

- **Data**: board TX through a 1 kOhm resistor to the module's RX. The module never needs to talk back, so its TX is left unconnected and one pin is enough.
- **Port**: any `Stream` wrapped in a `StreamPort`. `PrattBridge` uses `DFPLAYER_PORT`, which defaults to `Serial1`; on a board with a spare hardware serial port that is its TX pin. `SoftwareSerial` works as well.
- **Baud rate**: 9600.
- **Speaker**: the module's amplifier drives a small speaker directly (see [SOUND.md](SOUND.md) for the rating).
- **SD card**: FAT32, with the folder [`extras/sounds/sdcard/mp3`](../extras/sounds/sdcard/mp3) copied to the root, so that the card holds `/mp3/0001.mp3` to `/mp3/0011.mp3`. Track numbers and the card layout are in [SOUND.md](SOUND.md#putting-it-on-a-dfplayer).

```cpp
#define USE_DFPLAYER 1        // before the #include, or as a build flag
// ...
itruss::StreamPort dfPort(Serial1);
itruss::DfPlayer audio(dfPort);

void setup() {
  Serial1.begin(9600);
  audio.begin(24, millis());  // volume 0..30
  sculpture.attachAudio(&audio);
}
```

`begin()` selects the SD card and sets the volume, but holds all commands for 1.5 s while the module indexes the card, and spaces commands at least 60 ms apart because the module drops commands that arrive closer together. `sculpture.update()` keeps the player going; no extra call is needed in `loop()`.

> [!NOTE]
> The DFPlayer protocol is implemented from the module's published frame format and covered by unit tests, but it has not yet been run against a physical module.

## Push button

`PushButton` reads a debounced button with short and long presses.

```text
  ITRUSS_PIN_BUTTON ---- button ---- GND        (internal pull-up, no resistor)
```

```cpp
itruss::PushButton button(ITRUSS_PIN_BUTTON);  // activeLow = true, long press 1200 ms

void setup() { button.begin(); }

void loop() {
  const uint32_t now = millis();
  sculpture.update(now);
  switch (button.update(now)) {
    case itruss::PushButton::kShort: cells.tareAll(); break;
    case itruss::PushButton::kLong:  sculpture.structure().heal(now); break;
    default: break;
  }
}
```

- The one-argument form, `PushButton(pin)`, expects the button between the pin and GND and turns on the internal pull-up.
- `PushButton(pin, false)` is for a button between the pin and the supply with an external pull-down resistor, as on the 2021 build.
- The third argument is the long-press time in milliseconds (default 1200).
- `update()` must be called on every pass of `loop()`. It ignores changes shorter than 30 ms, reports `kShort` when a short press is released and `kLong` as soon as the button has been held for the long-press time; a long press does not also produce a short one.

What the examples do with it:

| Sketch | Short press | Long press |
|---|---|---|
| `ClassicTriangle` | tare | next colour palette |
| `TwoCellTriangle` | tare | (nothing) |
| `PrattBridge` | tare | heal now |
| `Legacy2021Hardware` | tare | calibrate every cell against the known weight on the apex |

## 16x2 character LCD

Any HD44780-style display whose class has `setCursor(column, row)` and `write(byte)` works: `LiquidCrystal`, `LiquidCrystal_I2C`, `hd44780` and others. `LcdDisplay<Lcd>` adapts it and `StatusDisplay` writes the live readout ([BEHAVIOUR.md](BEHAVIOUR.md#on-the-lcd) shows what appears on it). The parallel wiring of the 2021 build, as used by [`Legacy2021Hardware`](../examples/Legacy2021Hardware/Legacy2021Hardware.ino) on a Mega:

| LCD | RS | EN | D4 | D5 | D6 | D7 |
|---|---|---|---|---|---|---|
| Board pin | 2 | 3 | 4 | 5 | 6 | 7 |

```cpp
#include <LiquidCrystal.h>

LiquidCrystal lcd(2, 3, 4, 5, 6, 7);
itruss::LcdDisplay<LiquidCrystal> lcdPort(lcd);
itruss::StatusDisplay statusDisplay(lcdPort, 16);  // 16 or 20 columns

void setup() { lcd.begin(16, 2); }

void loop() {
  const uint32_t now = millis();
  sculpture.update(now);
  statusDisplay.update(sculpture.structure(), now);
}
```

Power, contrast and R/W are wired as for any HD44780 module in 4-bit mode; neither the 2021 sketch nor the example records how. `StatusDisplay` redraws at most every 200 ms (`setRefreshMs()` changes it), rewrites only the characters that changed, and never waits. `Legacy2021Hardware` is the only example with an LCD.

## The 2021 build

The original sculpture ran on an Arduino Mega 2560. Its pins are in [`extras/legacy/2021/Truss_Code/config.h`](../extras/legacy/2021/Truss_Code/config.h) and the LCD pins in the 2021 sketch itself; [`Legacy2021Hardware`](../examples/Legacy2021Hardware/Legacy2021Hardware.ino) uses exactly the same assignment, so nothing needs re-soldering.

| Part | Pins (Mega 2560) | `config.h` name |
|---|---|---|
| Load cell 1 (HX711) | SCK 8, DT 9 | `LOADCELL_SCK_PIN1`, `LOADCELL_DT_PIN1` |
| Load cell 2 (HX711) | SCK 10, DT 11 | `LOADCELL_SCK_PIN2`, `LOADCELL_DT_PIN2` |
| Load cell 3 (HX711) | SCK 13, DT 12 | `LOADCELL_SCK_PIN3`, `LOADCELL_DT_PIN3` |
| Member 1 LEDs | red 30, green 31, blue 32 | `RED_LED`, `GREEN_LED`, `BLUE_LED` |
| Member 2 LEDs | red 33, green 34, blue 35 | `RED_LED_2`, `GREEN_LED_2`, `BLUE_LED_2` |
| Member 3 LEDs | red 36, green 37, blue 38 | `RED_LED_3`, `GREEN_LED_3`, `BLUE_LED_3` |
| Calibration button | 52, to +5 V with a pull-down resistor | `BUTTON_PIN` |
| LCD 16x2 (parallel) | RS 2, EN 3, D4 4, D5 5, D6 6, D7 7 | in `Truss_Code.ino` |
| Buzzer (new, optional) | 46 | not in the 2021 build |

```text
  Mega 2560                                   
   8 ---- SCK  HX711 #1  DT ---- 9            30, 31, 32 ---- LEDs of member 1 (bottom tie)
  10 ---- SCK  HX711 #2  DT ---- 11           33, 34, 35 ---- LEDs of member 2 (right rafter)
  13 ---- SCK  HX711 #3  DT ---- 12           36, 37, 38 ---- LEDs of member 3 (left rafter)
  2..7 -- LCD RS, EN, D4..D7                  52 ------------ button to +5 V (pull-down)
                                              46 ------------ buzzer (optional, new)
```

Things to know about this wiring:

- Each amplifier has its own clock pin, so the example uses the per-clock constructor, `LoadCellArray<kMembers> cells(hal, kHxClock, kHxData)`.
- Pins 30 to 38 have no hardware PWM. The 2021 sketch called `analogWrite()` on them, which can only switch an LED fully on or off; the new firmware dims them in software with `leds.service()`.
- The 2021 sketch drove one shared pair of LEDs from all cells, and read only cells 1 and 2 (the call for cell 3 is commented out). The per-member LED pins of `config.h` were defined but never used. The new firmware gives every member its own LEDs and reads all three cells.
- The button is active-high, hence `PushButton button(kButtonPin, false)`.
- The example runs in model mode with the triangle preset, members 0 = bottom tie, 1 = right rafter, 2 = left rafter, and cells 1 to 3 in members 0 to 2. If cell 3 is unplugged, its member is inferred from the other two.
- The example refuses to build for anything but a Mega: `#if !defined(ARDUINO_AVR_MEGA2560) && !defined(ARDUINO_AVR_MEGA)`.

[REVIEW.md](REVIEW.md) describes the problems of the 2021 sketch in full.
