# Boards

Which boards the library supports, what the board profile sets for each, which example fits where, and what has and has not been verified. Wiring of the individual parts is in [WIRING.md](WIRING.md).

## Board families

[`BoardProfile.h`](../src/itruss/boards/BoardProfile.h) recognises the board from the macros its Arduino core defines and sets default pins and two flags. `ITRUSS_BOARD_NAME` is the name the [`SelfTest`](../examples/SelfTest/SelfTest.ino) sketch prints.

| `ITRUSS_BOARD_NAME` | Detected by | Pixels | Buzzer | Button | HX711 clock | HX711 data | Logic | Size | Boards compiled in CI | Example set in CI |
|---|---|---|---|---|---|---|---|---|---|---|
| `"AVR"` | `ARDUINO_ARCH_AVR` | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 5 V | small | Uno | small |
| | | | | | | | | | Nano, Leonardo | lean |
| `"Mega 2560"` | `ARDUINO_AVR_MEGA2560` or `ARDUINO_AVR_MEGA` | 6 | 11 | 7 | 22 | 23 to 28 | 5 V | big | Mega 2560 | all |
| `"megaAVR"` | `ARDUINO_ARCH_MEGAAVR` | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 5 V | big | Nano Every | big |
| `"Uno R4"` | `ARDUINO_ARCH_RENESAS` | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 5 V | big | Uno R4 Minima, Uno R4 WiFi | big |
| `"SAMD21"` | `ARDUINO_ARCH_SAMD` | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 3.3 V | big | Nano 33 IoT, MKR Zero | big |
| `"Teensy 2.0"` | `TEENSYDUINO` and `__AVR__` (Teensy 2.0, Teensy++ 2.0) | 6 | 9, through `tone()` | 7 | 2 | 3, 4, 5, A0, A1, A2 | 5 V | small (Teensy++ 2.0: big) | | |
| `"Teensy"` | `TEENSYDUINO`, any other Teensy | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 3.3 V | big | Teensy 4.0 | big |
| `"STM32"` | `ARDUINO_ARCH_STM32` | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 3.3 V | big | Nucleo-64 F411RE | big |
| `"nRF52 / mbed"` | `ARDUINO_ARCH_MBED`, `ARDUINO_ARCH_NRF52` or `ARDUINO_ARCH_NRF52840` | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 3.3 V | big | Nano 33 BLE (nRF52840, mbed) | big |
| `"ESP32"` | `ARDUINO_ARCH_ESP32` and `CONFIG_IDF_TARGET_ESP32` | 13 | 25 | 27 | 18 | 19, 23, 32, 33, 26, 14 | 3.3 V | big | ESP32 DevKit | big |
| `"ESP32-S3"` | `ARDUINO_ARCH_ESP32` and `CONFIG_IDF_TARGET_ESP32S3` | 4 | 5 | 6 | 7 | 15, 16, 17, 18, 10, 11 | 3.3 V | big | ESP32-S3 DevKit | big |
| `"ESP32-C3"` | `ARDUINO_ARCH_ESP32` and `CONFIG_IDF_TARGET_ESP32C3` | 10 | 3 | 9 | 4 | 5, 6, 7, 0, 1 (five cells at most) | 3.3 V | big | ESP32-C3 DevKit | big |
| `"ESP32 (other)"` | `ARDUINO_ARCH_ESP32`, any other chip (ESP32-S2, C6, H2, P4 ...) | none: the sketch names its pins, or the build stops with a message | | | | | 3.3 V | big | | |
| `"ESP8266"` | `ARDUINO_ARCH_ESP8266` | 14 | 12 | 0 | 16 | 4, 5, 13 (three cells at most) | 3.3 V | big | NodeMCU | small |
| `"RP2040"` | `ARDUINO_ARCH_RP2040` | 16 | 17 | 18 | 2 | 6, 7, 8, 9, 10, 11 | 3.3 V | big | Pico (Earle Philhower core), Pico (Arduino mbed core) | big |
| `"Arduino"` | none of the above | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 | 3.3 V | big | | |

The Pico on the Arduino mbed core is listed under RP2040 on the assumption, also made in [`Peripherals.h`](../src/itruss/arduino/Peripherals.h), that this core defines `ARDUINO_ARCH_RP2040`. If it does not, the board falls into the `"nRF52 / mbed"` branch (or, without `ARDUINO_ARCH_MBED`, the generic `"Arduino"` one), which has the Uno pin numbers instead.

"Logic" is the `ITRUSS_LOGIC_3V3` flag (1 = 3.3 V). "Size" is the `ITRUSS_BOARD_BIG` flag (1 = big). The 18 boards in the CI column are those of the `compile` job in [`.github/workflows/ci.yml`](../.github/workflows/ci.yml); ESP8266 pins are GPIO numbers (D5, D6, D3, D0; data D2, D1, D7). The generic `"Arduino"` branch assumes a modern 32-bit board; no board in CI falls into it.

The ESP32 family also names the serial pins for a DFPlayer on `Serial1` (`ITRUSS_PIN_DF_TX`, `ITRUSS_PIN_DF_RX`: 4 and 35 on an ESP32, 13 and 12 on an ESP32-S3, 2 and 8 on an ESP32-C3), because the core's own defaults for `Serial1` are the flash pins on core 2.x or pins the profile already uses on 3.x. [WIRING.md](WIRING.md#dfplayer-mini) has the details.

Board-specific notes on the default pins:

- **I2C**: the defaults keep clear of the I2C pins on the Uno, Nano, Mega and Pico. They do not on two boards. On the Leonardo and Micro (ATmega32U4), D2 and D3 are also SDA and SCL, and the defaults put the HX711 clock and the first data line there. On the ESP8266 the first two data pins, GPIO4 and GPIO5 (D2, D1), are its default I2C pins. The library uses no I2C; an I2C LCD or sensor on these boards needs the load-cell pins moved.
- **ESP32**: the LED data pin is GPIO13, not 16 or 17, which WROVER modules use for their PSRAM. GPIO35, the DFPlayer RX pin, is input-only; the driver only sends.
- **ESP32-C3**: five load-cell data pins, not six. The pin that is left, GPIO2, must be high when the chip starts, and an HX711 with a conversion waiting holds its data line low. The C3 has too few pins to avoid every strapping pin: the button is on GPIO9 (the BOOT button on most dev boards), the DFPlayer TX on GPIO2, which idles high, and the DFPlayer RX, which the driver does not use, on GPIO8 (the LED on many C3 boards).
- **ESP8266**: three load-cell data pins (GPIO4, GPIO5, GPIO13), and no more free pins. The clock is on GPIO16 (D0): it has no pull-up, which does not matter for an output, while a data pin without one would float when its amplifier is unplugged and look like a slow amplifier. A sketch with more than three cells stops the build with the `ITRUSS_REQUIRE_HX_PINS` message ([WIRING.md](WIRING.md#default-pins)), which is why the ESP8266 builds the small set in CI, without `PrattBridge` (five cells).
- **RP2040**: the data pins GP6 to GP11 keep clear of GP0 and GP1 (`Serial1`) and of GP4 and GP5 (the default I2C pins).
- **Pico on the mbed core** (the Arduino mbed core, and PlatformIO's `raspberrypi` platform, which uses it): Adafruit NeoPixel 1.15.1 and later do not compile there, because they call pico-sdk 2.x functions this core's older pico-sdk lacks. Install NeoPixel 1.15.0 (Arduino IDE) or let PlatformIO pick it: `library.json` limits NeoPixel to below 1.15.1 on `raspberrypi`, which gives 1.14.0 there. The Earle Philhower core has no such limit.

### Example sets in CI

| Set | Sketches | Boards |
|---|---|---|
| lean | `Minimal`, `ClassicTriangle`, `SimulatedDemo`, `Calibration`, `SelfTest` (no model mode) | Nano, Leonardo |
| small | the lean set plus `TwoCellTriangle` | Uno, ESP8266 |
| big | the small set plus `PrattBridge` | the other 13 boards |
| all | every sketch in `examples/`, including `Legacy2021Hardware` | Mega 2560 |

`TwoCellTriangle` is left out of the lean set because it does not fit: it needs 31434 B of flash on an Uno or Nano, 714 bytes more than a Nano leaves for sketches, and on a Leonardo it is 34438 B, 5766 bytes more than the 28672 B there ([Measured sizes](#measured-sizes)).

The workflow also builds seven option variants:

| Sketch | Option | Board |
|---|---|---|
| `PrattBridge` | `-DUSE_DFPLAYER=1` | Mega 2560, ESP32, ESP32-S3 |
| `ClassicTriangle` | `-DITRUSS_BUZZER_USE_TONE` (the buzzer on `tone()`) | Uno |
| `ClassicTriangle` | `-DUSE_SETTINGS=0` (no stored settings) | Uno |
| `ClassicTriangle`, `TwoCellTriangle` | `-DUSE_CONSOLE=0` | Mega 2560 |

It builds `SimulatedDemo` through PlatformIO for `uno`, `megaatmega2560`, `esp32dev` and `pico`, and its AVR job runs [`extras/avr-timers/run.py`](../extras/avr-timers/run.py) (see [Interrupts and timing](#interrupts-and-timing)).

## Big and small boards

`ITRUSS_BOARD_BIG` is 1, as the profile puts it, "on boards with more flash and RAM than an Uno: room for the 23-member bridge, and for the serial console in the sketches that have it as an option". Of the recognised families only the generic AVR branch (Uno, Nano, Leonardo, Micro, and any other `ARDUINO_ARCH_AVR` board that is not a Mega 2560) is small; the Leonardo's 2.5 KB of RAM counts as small too. The library does not read the flag; the examples do:

| Sketch | On a small board | On a big board |
|---|---|---|
| `ClassicTriangle` | no serial console (`USE_CONSOLE` defaults to `ITRUSS_BOARD_BIG`); reads stored settings, except on a Leonardo or Micro (`USE_SETTINGS` 0, see below) | serial console at 115200 baud, stored settings |
| `TwoCellTriangle` | no serial console and no stored settings; fits an Uno, not a Nano or Leonardo | serial console at 115200 baud, stored settings |
| `SimulatedDemo` | three members in direct mode, 36 LEDs | the 23-member cross-braced Pratt bridge in model mode, 184 LEDs |
| `PrattBridge` | refuses to build | builds |
| `Minimal`, `Calibration`, `SelfTest` | the same on every board | |

A Leonardo or Micro has 28 KB (28672 B) of flash for the sketch: its bootloader takes 4 KB of the chip's 32 KB. Its USB code takes 2 to 3 KB of those 28, so a sketch is 2 to 3 KB bigger there than on an Uno ([Measured sizes](#measured-sizes)). `ClassicTriangle` therefore does without stored settings there: `USE_SETTINGS` defaults to 0 on an ATmega32U4 without the console. Reading them back costs about 670 bytes (666 B, on an Uno and on a Leonardo alike); with it the sketch is 28944 B, 272 bytes more than there is room for. Copy the scales that the [Calibration](../examples/Calibration/Calibration.ino) sketch's `status` shows into the sketch instead ([CALIBRATION.md](CALIBRATION.md#boards-without-eeprom)).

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

The triangle in model mode (`TwoCellTriangle`) still fits an Uno, at 97 % of its flash, but not a Nano or a Leonardo. The 23-member bridge does not fit in 2 KB of RAM: on a Mega `PrattBridge` uses 4281 of 8192 bytes of static RAM.

On AVR boards with less than 4 KB of RAM (Uno, Nano, Leonardo, Micro) the solver is built without pivoting: `ITRUSS_SOLVER_PIVOTING` defaults to 0 there and to 1 everywhere else ([`TrussSolver.h`](../src/itruss/core/TrussSolver.h)). That saves about 520 bytes of flash (measured: 520 B with `TwoCellTriangle` on an Uno and on a Mega, 526 B with `PrattBridge` on a Mega). Pivoting is what lets 32-bit floats tell a mechanism from a structure once a truss has more than about a dozen joints. On the trusses that fit in 2 KB of RAM the plain factorisation gives the right verdict: the host tests build the solver that way too and check every case of the mechanism test on the presets up to 8 panels (17 joints), far more than such a board can hold.

`ITRUSS_SOLVER_PIVOTING` is a setting for the whole build. The library's own `.cpp` files are compiled separately from the sketch, so a `#define` in the sketch does not reach them: pass it as a build flag, for example `--build-property "compiler.cpp.extra_flags=-DITRUSS_SOLVER_PIVOTING=1"` with `arduino-cli`.

## Measured sizes

Flash and static RAM of the example sketches, built with Debian's avr-gcc 7.3.0 and the official AVR core's flags (`-Os -flto`, as the Arduino IDE uses). The IDE's own toolchain may come out a few hundred bytes different. "Static RAM" is the global variables. The library allocates nothing at run time, so for the sculpture itself that figure is final; the stack comes on top, and so does the pixel buffer that Adafruit NeoPixel allocates when the strip object is created (3 bytes per pixel: 108 B for 36 pixels, 690 B for the 230 of `PrattBridge`).

### Arduino Uno (32256 B flash, 2048 B RAM)

| Sketch | Flash | Static RAM |
|---|---|---|
| `Minimal` | 24500 B (75 %) | 1025 B (50 %) |
| `ClassicTriangle` | 25940 B (80 %) | 1056 B (51 %) |
| `TwoCellTriangle` | 31434 B (97 %) | 1029 B (50 %) |
| `SimulatedDemo` | 23298 B (72 %) | 758 B (37 %) |
| `Calibration` | 20746 B (64 %) | 675 B (32 %) |
| `SelfTest` | 13514 B (41 %) | 624 B (30 %) |
| `PrattBridge`, `Legacy2021Hardware` | stop the build with their `#error` message | |

On an Uno, `ClassicTriangle` and `TwoCellTriangle` are built without the console (`USE_CONSOLE` is 0 on small boards); `ClassicTriangle` keeps its stored settings.

### Arduino Nano (30720 B flash for sketches, 2048 B RAM)

The Nano has the Uno's chip, so the sketches are the same size, but its bootloader section leaves 30720 B for the sketch.

| Sketch | Flash | Static RAM |
|---|---|---|
| `Minimal` | 24500 B (79 %) | 1025 B (50 %) |
| `ClassicTriangle` | 25940 B (84 %) | 1056 B (51 %) |
| `TwoCellTriangle` | does not fit: 31434 B, 714 bytes over | |
| `SimulatedDemo` | 23298 B (75 %) | 758 B (37 %) |
| `Calibration` | 20746 B (67 %) | 675 B (32 %) |
| `SelfTest` | 13514 B (43 %) | 624 B (30 %) |

### Arduino Leonardo and Micro (ATmega32U4, 28672 B flash for sketches, 2560 B RAM)

| Sketch | Flash | Static RAM |
|---|---|---|
| `Minimal` | 27504 B (95 %) | 1163 B (45 %) |
| `ClassicTriangle` | 28278 B (98 %) | 1178 B (46 %) |
| `TwoCellTriangle` | does not fit: 34438 B, 5766 bytes over | |
| `SimulatedDemo` | 26302 B (91 %) | 896 B (35 %) |
| `Calibration` | 22974 B (80 %) | 640 B (25 %) |
| `SelfTest` | 15554 B (54 %) | 589 B (23 %) |

For `TwoCellTriangle` the linker reports "overflowed by 1670 bytes": that is measured against the chip's whole 32768 B, not against the 28672 B the bootloader leaves for the sketch.

A sketch is 2 to 3 KB bigger here than on an Uno (compare `Minimal`, `SimulatedDemo`, `Calibration` and `SelfTest`): that is the USB code. `ClassicTriangle` is built without stored settings here (`USE_SETTINGS` 0), so its figure is not comparable with the Uno's.

The Nano and the Leonardo therefore build the lean set of examples: `Minimal`, `ClassicTriangle`, `SimulatedDemo`, `Calibration` and `SelfTest`. Of the small boards only the Uno takes `TwoCellTriangle`.

### Arduino Mega 2560 (253952 B flash, 8192 B RAM)

| Sketch | Flash | Static RAM |
|---|---|---|
| `Minimal` | 25458 B (10 %) | 1025 B (12 %) |
| `ClassicTriangle` | 39496 B (15 %) | 1397 B (17 %) |
| `TwoCellTriangle` | 46342 B (18 %) | 1386 B (16 %) |
| `SimulatedDemo` (Pratt bridge) | 31318 B (12 %) | 3430 B (41 %) |
| `PrattBridge` | 48824 B (19 %) | 4281 B (52 %) |
| `Legacy2021Hardware` | 50928 B (20 %) | 1696 B (20 %) |
| `Calibration` | 21544 B (8 %) | 675 B (8 %) |
| `SelfTest` | 14316 B (5 %) | 624 B (7 %) |

On the Mega, `ClassicTriangle` and `TwoCellTriangle` include the serial console and stored settings.

No sizes are given here for the other boards: they have not been measured.

## Saving flash

On a small board:

1. **Use direct mode.** `DirectSculpture` leaves the solver out of the build. On an Uno, `ClassicTriangle` (direct, 3 cells) is 25940 B; `TwoCellTriangle` (model, 2 cells) is 31434 B.
2. **Leave out the serial console.** It needs about 12 KB of flash in `ClassicTriangle` and 13 KB in `TwoCellTriangle` (measured on a Mega: `ClassicTriangle` is 39496 B with it and 26910 B without, `TwoCellTriangle` 46342 B and 32920 B). It is already off by default on small boards; on a big board you can turn it off with `USE_CONSOLE=0`, either by editing the `#define` in the sketch or as a build flag:

   ```bash
   arduino-cli compile --fqbn arduino:avr:mega --build-property "compiler.cpp.extra_flags=-DUSE_CONSOLE=0" examples/ClassicTriangle
   ```

3. **Leave out the stored settings.** In `ClassicTriangle`, `USE_SETTINGS=0` drops the code that reads the record back: about 670 bytes (666 B on an Uno or a Leonardo). It is the default on a Leonardo or Micro without the console.
4. **Keep the buzzer on Timer 1's pin** (9 on an Uno, Nano, Leonardo or Micro). `Buzzer<9>` makes the tone with the timer and is smaller than `tone()`, which `ITRUSS_BUZZER_USE_TONE` or any other pin brings in: by 1044 B on an Uno or Nano and 1156 B on a Leonardo ([WIRING.md](WIRING.md#buzzer)).

In model mode the solver is built without pivoting on these boards, which saves about 520 bytes by itself ([above](#direct-mode-and-model-mode)).

Without the console, calibrate with the [`Calibration`](../examples/Calibration/Calibration.ino) sketch, which stores the result in EEPROM (see [CALIBRATION.md](CALIBRATION.md)). Of the two sketches above, `ClassicTriangle` loads that record, except on a Leonardo or Micro. `TwoCellTriangle` has stored settings only together with its console; without it, it uses the `kCountsPerPound` written in the sketch.

## Interrupts and timing

### An LED strip on an AVR

On AVR boards Adafruit NeoPixel holds interrupts off while it sends a frame: 10 microseconds per byte at 800 kHz, 30 microseconds per RGB LED. That is about 1 ms for the 36 LEDs of the triangle examples and 7 ms for the 230 of `PrattBridge`, at up to 50 frames a second (the light engine draws one every 20 ms at most). Three things are affected:

- **`millis()`**. Timer 0 runs on, but its overflow interrupt, which counts `millis()`, can be held back only once: beyond one overflow period (1024 microseconds) the rest of the time is lost. In the simavr simulator a Mega writing 230 LEDs 50 times a second counted 708 ms of `millis()` in 1000 ms, 29 % slow. On a Mega, `NeoPixelSink::show()` therefore puts the lost time back into the AVR core's `timer0_millis`, as FastLED does (`ITRUSS_FIX_MILLIS`, set automatically for the ATmega2560 and ATmega1280); measured the same way, `millis()` then counts 1002 ms in 1002 ms. On an Uno-class board nothing is done: 36 LEDs hold interrupts off for 1080 microseconds, 56 more than one overflow period, which costs `millis()` about 0.3 % at 50 frames a second; 40 LEDs would cost about 0.9 %. Nothing is done on the Nano Every (ATmega4809) either, although `PrattBridge` is among the sketches CI builds for it; how much its `millis()` loses with a long strip is untested.
- **Serial input**. On an AVR whose `Serial` is a UART (all of them here but the Leonardo and Micro, which have native USB), bytes that arrive while the strip is being written can be lost: the UART buffers only two. A command typed at that moment can come back as `unknown command - type 'help'`, as a usage line, or with a different value from the one you typed (`power 150 mA` after `power 1500`). Check the reply, and type the command again if it is wrong.
- **Sound**. The Timer 1 tone of `Buzzer<pin>` needs no interrupt, so it stays clean while the strip is written, unlike `tone()`, which is driven by an interrupt routine ([WIRING.md](WIRING.md#buzzer)).

[`extras/avr-timers/run.py`](../extras/avr-timers/run.py) checks the Timer 1 tone on a simulated Uno and Mega and `millis()` on a simulated Mega, in simavr; the CI's AVR job runs it.

On the ESP32, Adafruit NeoPixel sends the strip with the RMT peripheral and leaves interrupts on. On most other 32-bit boards it holds interrupts off while it sends, as on an AVR (on the RP2040 while it feeds the PIO). Nothing in the repository measures what a long strip does to `millis()` or to serial input on those boards (SAMD, STM32, Teensy, Renesas, RP2040, ESP8266): there, as on the Nano Every, it is untested, not known to be harmless.

### ESP32: the HX711 clock pulse

Each HX711 clock pulse is 1 microsecond high inside a critical section, because the chip powers down if its clock stays high for more than 60 microseconds. On the ESP32 family the critical section is a FreeRTOS one (`portENTER_CRITICAL`): before version 2 of the ESP32 core, `noInterrupts()` did nothing at all.

### STM32: saving settings

Most STM32 chips have no EEPROM: the core keeps it in flash, and its `EEPROM.write()` erases and rewrites a whole flash sector for every byte. `BoardStorage` uses the core's buffered calls instead: `save()` collects the record in RAM, and the sector is erased once, when the record is committed at the end of `save()`. The commit then reads the flash back into the RAM copy, so the check that `save()` makes afterwards reads what the flash really holds.

The STM32L0 and L1 chips have a real data EEPROM (their headers define `DATA_EEPROM_BASE`), and the core has no buffered calls for them. There `BoardStorage` writes byte by byte, as on an AVR. Neither path has been compiled with the real core yet (see [What has and has not been verified](#what-has-and-has-not-been-verified)).

### ESP8266: long loops

An ESP8266 resets itself if `loop()` keeps it busy for seconds without giving its system tasks a turn. The `SelfTest` sketch's 5-second load-cell and button tests call `yield()` on every pass for that reason; do the same in long loops of your own.

## Adding a board

A board the profile does not recognise falls into one of two catch-all branches: any other `ARDUINO_ARCH_AVR` board is treated as a small 5 V board, and any other core gets `ITRUSS_BOARD_NAME` `"Arduino"` as a big 3.3 V board. Both use the Uno pins (6, 9, 7, 2 and 3, 4, 5, A0, A1, A2). If those pins exist and are free on your board, the examples build unchanged.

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

`ITRUSS_PIN_HX_DATA` must be a brace list, with an entry for every cell the sketch uses (`ITRUSS_REQUIRE_HX_PINS` counts them). The two flags, `ITRUSS_BOARD_BIG` and `ITRUSS_LOGIC_3V3`, can be defined the same way on any board, for example `#define ITRUSS_BOARD_BIG 1` for an AVR with more RAM: each branch of the profile only sets `ITRUSS_DEFAULT_BIG` and `ITRUSS_DEFAULT_3V3`, and the flags take those values only if the sketch has not defined them.

To make a board family a permanent part of the library, add a branch to `BoardProfile.h` in the same form as the existing ones, before the top-level `#else` (the one that leads into the Uno R4, SAMD21, megaAVR, Teensy, STM32, nRF52 / mbed, AVR and generic branches, which all share the Uno pins):

```cpp
#elif defined(ARDUINO_ARCH_MYBOARD)

#define ITRUSS_BOARD_NAME "My board"
#define ITRUSS_DEFAULT_PIXELS 6
#define ITRUSS_DEFAULT_BUZZER 9
#define ITRUSS_DEFAULT_BUTTON 7
#define ITRUSS_DEFAULT_HX_CLOCK 2
#define ITRUSS_DEFAULT_HX_DATA {3, 4, 5, 6, 7, 8}
#define ITRUSS_DEFAULT_HX_MAX 6
#define ITRUSS_DEFAULT_3V3 1
#define ITRUSS_DEFAULT_BIG 1
```

`ARDUINO_ARCH_MYBOARD` stands for whatever macro your core defines. List only pins that are free on the board in `ITRUSS_DEFAULT_HX_DATA`, and set `ITRUSS_DEFAULT_HX_MAX` to their number. If `Serial1` needs its pins named for a DFPlayer, as on the ESP32 family, add `ITRUSS_DEFAULT_DF_TX` and `ITRUSS_DEFAULT_DF_RX`. Choose pins that avoid the serial pins, boot-strapping pins and the default I2C pins, as the existing branches do, and add the board to the `compile` matrix in [`ci.yml`](../.github/workflows/ci.yml).

Beyond pins, the library's Arduino glue uses only this much of the core, in [`ArduinoHal.h`](../src/itruss/arduino/ArduinoHal.h): `pinMode`, `digitalWrite`, `digitalRead`, `delayMicroseconds`, `noInterrupts`/`interrupts`, `tone`/`noTone` and the `Stream` class with its `availableForWrite()`, plus `analogWrite` and `micros` for plain LEDs ([`Pixels.h`](../src/itruss/arduino/Pixels.h)). Four places go below that API: on the ESP32 family the critical section is a FreeRTOS one (`portENTER_CRITICAL`); on the classic AVR boards `Buzzer<pin>` drives Timer 1's registers; on a Mega `NeoPixelSink` adds to the AVR core's `timer0_millis` ([Interrupts and timing](#interrupts-and-timing)); and on STM32 `BoardStorage` uses the core's buffered EEPROM calls ([STM32: saving settings](#stm32-saving-settings)).

Settings are kept in EEPROM where the core has an EEPROM library; [`Peripherals.h`](../src/itruss/arduino/Peripherals.h) lists which cores do, and `ITRUSS_HAS_EEPROM` can be defined to override its choice. On SAMD and mbed boards there is no EEPROM, so calibration is not kept across power cycles and has to be put into the sketch; `save` there answers `NOT saved: no working storage on this board`. On ESP32, ESP8266, RP2040 and STM32 the EEPROM is emulated in flash, and `save` goes by the flash, not only by the copy the core keeps in RAM: on the ESP32, ESP8266 and RP2040 it takes the result of `EEPROM.commit()`, and on the STM32 it reads the flash back ([STM32: saving settings](#stm32-saving-settings)). `NOT saved` there means that the flash did not take the record.

## What has and has not been verified

| Verified | How |
|---|---|
| The library's logic: solver, failure state machine, light and sound engines, HX711 driver, console, settings | 166 host test cases (7137 checks), and the 27 truss test cases again (207 checks) with the solver built as on 2 KB boards, 0 failures. Built with GCC 13 and with Clang 18, the library with strict warnings and `-Werror`; the GCC build runs under AddressSanitizer and UBSan |
| AVR builds for Uno, Nano, Mega and Leonardo | compiled locally with avr-gcc; the sizes above are from those builds |
| AVR arithmetic matches the desktop | the test program runs on a simulated ATmega2560 (simavr), and its output matches the desktop build: integers exactly, decimals to within 1.5 units of the last printed digit |
| The buzzer on Timer 1, and `millis()` on a Mega with a long strip | [`extras/avr-timers`](../extras/avr-timers/run.py) runs on a simulated Uno and Mega (simavr): the pitch is right with interrupts off, the timer is put back, and `millis()` keeps time ([Interrupts and timing](#interrupts-and-timing)) |
| The whole chain, interactively | the browser [simulator](SIMULATOR.md) runs the same sources as WebAssembly |

| Not verified | |
|---|---|
| A physical sculpture | Version 3 has not been run with real load cells, LEDs, DFPlayer or LCD on any board. [BRINGUP.md](BRINGUP.md) is the procedure for the first power-up. |
| Builds for the other boards | The Nano Every (megaAVR), ESP32, ESP8266, RP2040, SAMD, Renesas, nRF52 / mbed, STM32 and Teensy builds exist only as jobs of the CI workflow, with its 18-board compile matrix, and that workflow has not run yet. Nothing has been compiled for these boards, so the code written for one family only (the ESP32 critical section and DFPlayer pins, the STM32 EEPROM calls, `BoardStorage::commit()` on the boards that emulate EEPROM in flash) has not been compiled at all. Until the workflow has run green, every board in the table above other than the Uno, Nano, Leonardo and Mega "should build"; none is known to build. |
| `millis()` with a long strip on boards other than the Mega, and serial input while a long strip is written on any board | untested ([Interrupts and timing](#interrupts-and-timing)) |
| Sizes on the other boards | not measured |
