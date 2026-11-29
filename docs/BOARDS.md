# Boards

Which boards the library supports, what the board profile sets for each, which example fits where, and what has and has not been verified. Wiring of the individual parts is in [WIRING.md](WIRING.md).

## Board families

[`BoardProfile.h`](../src/itruss/boards/BoardProfile.h) recognises the board from the macros its Arduino core defines and sets default pins and two flags. `ITRUSS_BOARD_NAME` is the name the [`SelfTest`](../examples/SelfTest/SelfTest.ino) sketch prints.

| `ITRUSS_BOARD_NAME` | Detected by | Pixels | Buzzer | Button | HX711 clock | HX711 data | Logic | Size | Boards compiled in CI | Example set in CI |
|---|---|---|---|---|---|---|---|---|---|---|
| `"AVR"` | `ARDUINO_ARCH_AVR` | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 5 V | small | Uno, Nano | small |
| | | | | | | | | | Leonardo | 32u4 |
| `"Mega 2560"` | `ARDUINO_AVR_MEGA2560` or `ARDUINO_AVR_MEGA` | 6 | 9 | 7 | 22 | 23 to 28 | 5 V | big | Mega 2560 | all |
| `"megaAVR"` | `ARDUINO_ARCH_MEGAAVR` | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 5 V | big | Nano Every | big |
| `"Uno R4"` | `ARDUINO_ARCH_RENESAS` | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 5 V | big | Uno R4 Minima, Uno R4 WiFi | big |
| `"SAMD21"` | `ARDUINO_ARCH_SAMD` | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 3.3 V | big | Nano 33 IoT, MKR Zero | big |
| `"Teensy"` | `TEENSYDUINO` | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 3.3 V | big | Teensy 4.0 | big |
| `"STM32"` | `ARDUINO_ARCH_STM32` | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 3.3 V | big | Nucleo-64 F411RE | big |
| `"ESP32"` | `ARDUINO_ARCH_ESP32` | 16 | 25 | 27 | 18 | 19, 23, 32, 33, 26, 14 | 3.3 V | big | ESP32 DevKit | big |
| `"ESP32-S3"` | `ARDUINO_ARCH_ESP32` and `CONFIG_IDF_TARGET_ESP32S3` | 4 | 5 | 6 | 7 | 15, 16, 17, 18, 10, 11 | 3.3 V | big | ESP32-S3 DevKit | big |
| `"ESP32-C3"` | `ARDUINO_ARCH_ESP32` and `CONFIG_IDF_TARGET_ESP32C3` | 10 | 3 | 9 | 4 | 5, 6, 7, 0, 1, 2 | 3.3 V | big | ESP32-C3 DevKit | big |
| `"ESP8266"` | `ARDUINO_ARCH_ESP8266` | 14 | 12 | 0 | 5 | 4, 13, 16 (three cells at most) | 3.3 V | big | NodeMCU | big |
| `"RP2040"` | `ARDUINO_ARCH_RP2040` | 16 | 17 | 18 | 2 | 3, 4, 5, 6, 7, 8 | 3.3 V | big | Pico (Earle Philhower core), Pico (Arduino mbed core) | big |
| `"Arduino"` | none of the above | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 5 V (flag 0) | big | Nano 33 BLE (nRF52840, mbed) | big |

The Pico on the Arduino mbed core is listed under RP2040 on the assumption, also made in [`Peripherals.h`](../src/itruss/arduino/Peripherals.h), that this core defines `ARDUINO_ARCH_RP2040`; if it does not, the board falls into the generic `"Arduino"` branch, which has different default pins.

"Logic" is the `ITRUSS_LOGIC_3V3` flag (1 = 3.3 V). "Size" is the `ITRUSS_BOARD_BIG` flag (1 = big). The 18 boards in the CI column are those of the `compile` job in [`.github/workflows/ci.yml`](../.github/workflows/ci.yml); ESP8266 pins are GPIO numbers (D5, D6, D3, D1; data D2, D7, D0).

> [!NOTE]
> The Nano 33 BLE is a 3.3 V board, but it falls into the generic `"Arduino"` branch, where `ITRUSS_LOGIC_3V3` stays 0. No code reads the flag, so nothing behaves differently; just do not rely on it to tell you the board's logic level.

Two board-specific cautions about the default pins:

- **Leonardo and Micro**: on the ATmega32U4, D2 and D3 are also the I2C pins (SDA, SCL). The defaults put the HX711 clock and the first data line there, so an I2C LCD on these boards needs the load-cell pins moved.
- **ESP8266**: only three load-cell data pins are defined; entries 4 to 6 of the list repeat pin 16. `PrattBridge` (five cells) compiles for the ESP8266 in CI, but with the default pins three of its cells would share one data pin. Give it its own `ITRUSS_PIN_HX_DATA`, or use a board with more free pins.

### Example sets in CI

| Set | Sketches |
|---|---|
| small | `Minimal`, `ClassicTriangle`, `TwoCellTriangle`, `SimulatedDemo`, `Calibration`, `SelfTest` |
| 32u4 | `Minimal`, `ClassicTriangle`, `SimulatedDemo`, `Calibration`, `SelfTest` (no `TwoCellTriangle`: it does not fit) |
| big | the small set plus `PrattBridge` |
| all | every sketch in `examples/`, including `Legacy2021Hardware` |

The workflow also builds three option variants on the Mega (`PrattBridge` with `-DUSE_DFPLAYER=1`, `ClassicTriangle` and `TwoCellTriangle` with `-DUSE_CONSOLE=0`), and builds `SimulatedDemo` through PlatformIO for `uno`, `megaatmega2560`, `esp32dev` and `pico`.

## Big and small boards

`ITRUSS_BOARD_BIG` is 1 on boards with enough RAM for the 23-member bridge, as the profile puts it "more than the 2 KB of an Uno". Of the recognised families only the generic AVR branch (Uno, Nano, Leonardo, and any other `ARDUINO_ARCH_AVR` board that is not a Mega 2560) is small; the Leonardo's 2.5 KB counts as small too. The library does not read the flag; the examples do:

| Sketch | On a small board | On a big board |
|---|---|---|
| `ClassicTriangle`, `TwoCellTriangle` | no serial console (`USE_CONSOLE` defaults to `ITRUSS_BOARD_BIG`) | serial console at 115200 baud |
| `SimulatedDemo` | three members in direct mode, 36 LEDs | the 23-member cross-braced Pratt bridge in model mode, 184 LEDs |
| `PrattBridge` | refuses to build | builds |
| `Minimal`, `Calibration`, `SelfTest` | the same on every board | |

`PrattBridge` stops the build on small boards with:

```cpp
#if !ITRUSS_BOARD_BIG
#error "PrattBridge needs more RAM than an Uno/Nano has. Try ClassicTriangle on this board."
#endif
```

`Legacy2021Hardware` builds only on a Mega, because it uses the pin numbers of the 2021 build:

```cpp
#if !defined(ARDUINO_AVR_MEGA2560) && !defined(ARDUINO_AVR_MEGA)
#error "Legacy2021Hardware uses the pin numbers of an Arduino Mega 2560."
#endif
```

## Direct mode and model mode

The two ways to build a sculpture differ a lot in cost.

**Direct mode**, `DirectSculpture<Members>`: one load cell per member, and member *n* shows what cell *n* measures, as the 2020 and 2021 sketches did. There is no truss geometry and the structural solver is never started; a sketch that only ever calls `beginDirect()` (which `DirectSculpture::begin()` does) never takes the address of the solver functions, so the linker drops them. This is what fits on an Uno, Nano or Leonardo. `Minimal`, `ClassicTriangle` and the small-board build of `SimulatedDemo` use it.

```cpp
itruss::DirectSculpture<3> sculpture;
sculpture.setCapacityAll(20.0f, 12.0f);
sculpture.behavior().directCollapseCount = 1;
```

**Model mode**, `Sculpture<Joints, Members, Loads, Sensors>`: you describe the truss, say where the sensors are, and the solver infers the force in every member from a few sensors. It needs the solver code and its matrices, all allocated statically from the template arguments. `TwoCellTriangle`, `PrattBridge`, `Legacy2021Hardware` and the big-board build of `SimulatedDemo` use it.

```cpp
itruss::Sculpture<12, 23, 5, 5> sculpture;  // joints, members, load points, sensors
itruss::presets::pratt(sculpture.truss(), 6, 0.30f, 0.30f, true);
for (uint8_t i = 0; i < 5; ++i) sculpture.addLoadSensor(i);
```

The triangle in model mode (`TwoCellTriangle`) still fits an Uno, at 92 % of its flash. The 23-member bridge does not fit in 2 KB of RAM: on a Mega `PrattBridge` uses 4210 of 8192 bytes.

## Measured sizes

Flash and static RAM as reported by avr-gcc for the example sketches. "Static RAM" is the global variables. The library allocates nothing at run time, so for the sculpture itself that figure is final; the stack comes on top, and so does the pixel buffer that Adafruit NeoPixel allocates when the strip object is created (3 bytes per pixel: 108 B for 36 pixels, 690 B for the 230 of `PrattBridge`).

### Arduino Uno (32256 B flash, 2048 B RAM)

| Sketch | Flash | Static RAM |
|---|---|---|
| `Minimal` | 23194 B (71 %) | 979 B |
| `ClassicTriangle` | 24654 B (76 %) | 1010 B |
| `TwoCellTriangle` | 29800 B (92 %) | 998 B |
| `SimulatedDemo` | 22496 B (69 %) | 757 B |
| `Calibration` | 18986 B (58 %) | |
| `SelfTest` | 13740 B (42 %) | |

On an Uno, `ClassicTriangle` and `TwoCellTriangle` are built without the console (`USE_CONSOLE` is 0 on small boards).

### Arduino Mega 2560

| Sketch | Flash | Static RAM |
|---|---|---|
| `ClassicTriangle` | 37462 B | |
| `TwoCellTriangle` | 43124 B | |
| `SimulatedDemo` (Pratt bridge) | 30008 B | 3444 B |
| `PrattBridge` | 46052 B (18 %) | 4210 of 8192 B |
| `Legacy2021Hardware` | 45890 B | |
| `Calibration` | 19782 B | |
| `SelfTest` | 15054 B | |

On the Mega, `ClassicTriangle` and `TwoCellTriangle` include the serial console.

### Arduino Leonardo and Micro (ATmega32U4, 28672 B flash)

| Sketch | Flash |
|---|---|
| `ClassicTriangle` | 27778 B (96 %) |
| `SimulatedDemo` | 25620 B (89 %) |
| `Calibration` | 21214 B |
| `SelfTest` | 15896 B |
| `TwoCellTriangle` | does not fit: 156 bytes over |

### Arduino Nano with the old bootloader (30720 B flash)

| Sketch | Flash |
|---|---|
| `ClassicTriangle` | 80 % |
| `TwoCellTriangle` | 97 % |

No sizes are given here for the non-AVR boards: they have not been measured.

## Saving flash

On a small board, in order of effect:

1. **Use direct mode.** `DirectSculpture` leaves the solver out of the build. On an Uno, `ClassicTriangle` (direct, 3 cells) is 24654 B; `TwoCellTriangle` (model, 2 cells) is 29800 B.
2. **Leave out the serial console.** `ClassicTriangle` and `TwoCellTriangle` say it needs about 9 KB of flash. It is already off by default on small boards; on a big board you can turn it off with `USE_CONSOLE=0`, either by editing the `#define` in the sketch or as a build flag:

```bash
arduino-cli compile --fqbn arduino:avr:mega --build-property "compiler.cpp.extra_flags=-DUSE_CONSOLE=0" examples/ClassicTriangle
```

Without the console, calibrate with the [`Calibration`](../examples/Calibration/Calibration.ino) sketch, which stores the result in EEPROM (see [CALIBRATION.md](CALIBRATION.md)). Of the two sketches above only `ClassicTriangle` loads that record; `TwoCellTriangle` has no `Settings` object and always uses the `kCountsPerPound` written in the sketch.

## Adding a board

A board the profile does not recognise falls into one of two catch-all branches: any other `ARDUINO_ARCH_AVR` board is treated as a small 5 V board, and any other core gets `ITRUSS_BOARD_NAME` `"Arduino"` as a big 5 V board. Both use the Uno pins (6, 9, 7, 2 and 3, 4, 5, A0, A1, A2). If those pins exist and are free on your board, the examples build unchanged.

Otherwise, define the pins in the sketch before including the library:

```cpp
#define ITRUSS_PIN_PIXELS 12
#define ITRUSS_PIN_BUZZER 13
#define ITRUSS_PIN_BUTTON 14
#define ITRUSS_PIN_HX_CLOCK 15
#define ITRUSS_PIN_HX_DATA {16, 17, 18, 19, 20, 21}
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>
```

`ITRUSS_PIN_HX_DATA` must be a brace list. The two flags can be defined the same way, but only where the board's branch does not set them itself: `ITRUSS_BOARD_BIG` only in the generic AVR branch (for example `#define ITRUSS_BOARD_BIG 1` for an AVR with more RAM), `ITRUSS_LOGIC_3V3` in the AVR, Mega 2560, megaAVR, Uno R4 and generic `"Arduino"` branches. Where a branch defines a flag, a sketch should not redefine it.

To make a board family a permanent part of the library, add a branch to `BoardProfile.h` in the same form as the existing ones, before the top-level `#else` (the one that leads into the Uno R4, SAMD21, megaAVR, Teensy, STM32, AVR and generic branches, which all share the Uno pins):

```cpp
#elif defined(ARDUINO_ARCH_MYBOARD)

#define ITRUSS_BOARD_NAME "My board"
#define ITRUSS_DEFAULT_PIXELS 6
#define ITRUSS_DEFAULT_BUZZER 9
#define ITRUSS_DEFAULT_BUTTON 7
#define ITRUSS_DEFAULT_HX_CLOCK 2
#define ITRUSS_DEFAULT_HX_DATA {3, 4, 5, 6, 7, 8}
#define ITRUSS_LOGIC_3V3 1
#define ITRUSS_BOARD_BIG 1
```

`ARDUINO_ARCH_MYBOARD` stands for whatever macro your core defines. Choose pins that avoid the serial pins, boot-strapping pins and the default I2C pins, as the existing branches do, and add the board to the `compile` matrix in [`ci.yml`](../.github/workflows/ci.yml).

Beyond pins, the library's Arduino glue uses only this much of the core, in [`ArduinoHal.h`](../src/itruss/arduino/ArduinoHal.h): `pinMode`, `digitalWrite`, `digitalRead`, `delayMicroseconds`, `noInterrupts`/`interrupts`, `tone`/`noTone` and the `Stream` class, plus `analogWrite` for plain LEDs ([`Pixels.h`](../src/itruss/arduino/Pixels.h)). Settings are kept in EEPROM where the core has an EEPROM library; [`Peripherals.h`](../src/itruss/arduino/Peripherals.h) lists which cores do, and `ITRUSS_HAS_EEPROM` can be defined to override its choice. On SAMD and mbed boards there is no EEPROM, so calibration is not kept across power cycles and has to be put into the sketch.

## What has and has not been verified

| Verified | How |
|---|---|
| The library's logic: solver, failure state machine, light and sound engines, HX711 driver, console, settings | 127 host unit-test cases, 0 failures; built with `-Werror`, run under AddressSanitizer and UBSan |
| AVR builds for Uno, Nano, Mega and Leonardo | compiled with avr-gcc; the sizes above are from those builds |
| AVR arithmetic matches the desktop | the test program runs on a simulated ATmega2560 (simavr) with output identical to the desktop build |
| Non-AVR families compile against the Arduino API | the sources are type-checked against the Arduino core API |
| The whole chain, interactively | the browser [simulator](SIMULATOR.md) runs the same sources as WebAssembly |

| Not verified | |
|---|---|
| A physical sculpture | Version 3 has not been run with real load cells, LEDs, DFPlayer or LCD on any board. [BRINGUP.md](BRINGUP.md) is the procedure for the first power-up. |
| Non-AVR builds | The CI workflow, with its 18-board compile matrix, had not yet run on GitHub when this was written. Until it has run green, every non-AVR board in the table above "should build"; none is known to build. |
| Non-AVR sizes | not measured |
