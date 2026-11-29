# Interactive Sculpture Truss

**A truss you can push on, that shows you what the push does.** Load cells feel the force; an Arduino works out the tension and compression in every member and paints it in light. Push too hard and a member snaps, in light and sound only, the load finds another path, and if there is none the whole structure collapses and then welds itself back together.

[![CI](https://github.com/evan-kristof/InteractiveSculpture/actions/workflows/ci.yml/badge.svg)](https://github.com/evan-kristof/InteractiveSculpture/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

[![The demo: a bridge truss is loaded until a brace buckles and the structure collapses](docs/media/demo.gif)](docs/media/demo.mp4)

**[Watch the 54-second demo with sound](docs/media/demo.mp4)**. What you see in it is the firmware itself, compiled to WebAssembly and running in the [simulator](docs/SIMULATOR.md): the same code that goes on the board decides every colour, every sound and the moment of every failure.

| | | | |
|:-:|:-:|:-:|:-:|
| ![](docs/media/still-loaded.jpg) | ![](docs/media/still-warning.jpg) | ![](docs/media/still-buckled.jpg) | ![](docs/media/still-collapse.jpg) |
| **Load.** Red is tension, blue is compression, brightness is how hard the member works. | **Warning.** Near its limit a member pulses and the structure creaks. | **Snap.** A brace buckles. Its partner takes the load. | **Collapse.** No path left. Let go and it heals. |

## What it does

- **Shows every member from a few sensors.** Describe the truss once; a structural solver (the direct stiffness method, running on the microcontroller) turns two or five load cells into the force in three or twenty-three members. Or skip the model and give each member its own cell, as the original builds did.
- **Fails like a structure.** Each member has a virtual capacity in tension and in buckling. Past it the member snaps, the solver re-distributes the load over what is left, and a truss with no redundancy left collapses. Nothing physical breaks.
- **Light with meaning.** Colour for tension or compression, heat for utilization, bands that flow outwards where a member is pulled and inwards where it is squeezed. Four palettes, two of them chosen with colour-blind visitors in mind. A current limiter keeps the supply safe, and no effect flashes more than three times in any second, on the sculpture as a whole or on any one member.
- **Sound.** Creaks that follow the *change* of load, a groan near the limit, a crack for rupture, a crunch for buckling, a crash, a chime when it heals. On a buzzer, or as samples on a DFPlayer Mini; the sample pack is in the repository.
- **Written for the boards you have.** One library for classic AVR boards (Uno, Nano, Mega, Leonardo), the Nano Every, Uno R4, SAMD, nRF52, ESP32, ESP8266, RP2040, Teensy 4 and STM32. Default pins live in one header; the little code that depends on a board's Arduino core is in the Arduino glue.
- **Built to be left alone.** No `delay()`, no waiting for a sensor, and the telemetry stream never waits for the serial port. An unplugged load cell is detected and shown, not hung on. Calibration is per cell and survives power cycles, except on the SAMD and mbed boards, which have no EEPROM. No heap.
- **Tested.** 166 unit test cases on the desktop, built with GCC and with Clang; a parity check that runs the AVR build in a simulator and compares it line by line with the desktop build; a check of the AVR timer code in the same simulator; and a CI workflow, not yet run, that compiles the examples for 18 boards.

## Status

Version 3 is a rewrite of the 2020 and 2021 capstone sketches. Read this before you rely on it:

| Verified | How |
|---|---|
| Logic (solver, failure state machine, light and sound engines, HX711 driver, console, settings) | 166 host test cases (7137 checks), and the 27 truss and solver cases again with the solver built as on 2 KB boards (207 checks). All pass with GCC 13 under AddressSanitizer and UBSan, and with Clang 18 without them. Both builds of the library use `-Werror`. |
| AVR builds: Uno, Nano, Mega, Leonardo | compiled locally with avr-gcc 7.3.0; sizes in [BOARDS.md](docs/BOARDS.md) |
| AVR arithmetic agrees with desktop | the test program runs on a simulated ATmega2560 (simavr) with identical output |
| AVR timers: the buzzer on Timer 1, `millis()` on a Mega with a long strip | measured on a simulated Uno and Mega (simavr) |
| The whole chain, interactively | the browser simulator runs the same sources as WebAssembly |

| Not yet verified | |
|---|---|
| **A physical sculpture** | Version 3 has not been run on real load cells and LEDs. [BRINGUP.md](docs/BRINGUP.md) is the step-by-step first power-up, written to find problems one at a time. |
| Nano Every and 32-bit boards | Not compiled yet. CI has a compile job for each board, but it has not run. Until it has run green on GitHub, treat the code for these boards as unchecked, above all the parts written for one family only (the ESP32 critical section and DFPlayer pins, the STM32 EEPROM calls, `BoardStorage::commit()` on the boards that emulate EEPROM in flash). How `millis()` fares on them while a long LED strip is written has not been measured either. |
| The sound pack by ear | The samples are synthesised and were tuned by measurement, not by listening. Replace any you do not like ([SOUND.md](docs/SOUND.md)). |

## Try it without hardware

```bash
git clone https://github.com/evan-kristof/InteractiveSculpture.git
```

```bash
cd InteractiveSculpture && python3 -m http.server 8000
```

Open <http://localhost:8000/simulator/>, drag a joint, click a hanger to add weight, or press **Play demo**. Details in [SIMULATOR.md](docs/SIMULATOR.md).

## Build one

For the smallest sculpture, a triangle with a load cell in each member:

| Part | Quantity |
|---|---|
| Arduino Uno, Nano or anything newer | 1 |
| Load cell with HX711 amplifier | 3 |
| WS2812B LED strip, 36 pixels | 1 |
| Piezo buzzer | 1 |
| 5 V supply, 2 A | 1 |

1. Install the library: download this repository as a ZIP and use **Sketch > Include Library > Add .ZIP Library** in the Arduino IDE, or copy the folder into your `Arduino/libraries` directory. Install **Adafruit NeoPixel** from the Library Manager as well. (PlatformIO: add the repository URL to `lib_deps`.)
2. Wire it as in [WIRING.md](docs/WIRING.md). On an Uno: HX711 clock on D2 (shared), data on D3 to D5, LED data on D6, buzzer on D9.
3. Upload **File > Examples > InteractiveTruss > Minimal**:

```cpp
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>

using namespace itruss;

const uint8_t kMembers = 3;
const uint8_t kPixelsPerMember = 12;
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
ITRUSS_REQUIRE_HX_PINS(kHxData, kMembers);

ArduinoHal hal;
LoadCellArray<kMembers> cells(hal, ITRUSS_PIN_HX_CLOCK, kHxData);
Adafruit_NeoPixel strip(kMembers * kPixelsPerMember, ITRUSS_PIN_PIXELS, NEO_GRB + NEO_KHZ800);
NeoPixelSink<Adafruit_NeoPixel> pixels(strip);
Buzzer<ITRUSS_PIN_BUZZER> buzzer;
DirectSculpture<kMembers> sculpture;

void setup() {
  strip.begin();
  strip.show();

  cells.begin(millis());
  cells.setCalibrationAll(27470.0f);             // counts per pound: see docs/CALIBRATION.md
  cells.reportTo(&sculpture.structure());

  sculpture.setCapacityAll(20.0f, 12.0f);        // "ruptures" at 20 lb, "buckles" at 12 lb
  sculpture.behavior().directCollapseCount = 1;  // a triangle has no spare member
  sculpture.attachSensors(&cells);
  sculpture.attachPixels(&pixels);
  sculpture.attachAudio(&buzzer);
  sculpture.lights().mapEvenly(kMembers, kPixelsPerMember);
  sculpture.lights().config().maxMilliamps = 1500;  // what the 5 V supply can spare for LEDs

  sculpture.begin(millis());
  cells.tareAll();                               // zero the cells: hands off for a second
}

void loop() {
  sculpture.update(millis());
}
```

4. Calibrate ([CALIBRATION.md](docs/CALIBRATION.md)), then follow [BRINGUP.md](docs/BRINGUP.md).

To drive many members from a few cells, describe the truss instead. Two cells are enough for all three members of the triangle; five hanger cells drive the 23 members of the bridge in the video:

```cpp
Sculpture<12, 23, 5, 5> sculpture;                       // joints, members, load points, sensors

presets::pratt(sculpture.truss(), 6, 1.0f, 1.0f, true);  // six panels, cross-braced
sculpture.truss().setCapacityBySlenderness(40.0f, 18.0f, 1.0f);
for (uint8_t k = 0; k < 5; ++k) sculpture.addLoadSensor(k);
```

## Examples

| Sketch | What it is | Smallest board |
|---|---|---|
| [`Minimal`](examples/Minimal/Minimal.ino) | The sketch above | Uno |
| [`ClassicTriangle`](examples/ClassicTriangle/ClassicTriangle.ino) | The original sculpture, complete: stored calibration (except on a Leonardo or Micro), button, and a console on boards bigger than an Uno | Uno |
| [`TwoCellTriangle`](examples/TwoCellTriangle/TwoCellTriangle.ino) | Two cells, three members: the smallest use of the solver | Uno (too big for a Nano or a Leonardo) |
| [`PrattBridge`](examples/PrattBridge/PrattBridge.ino) | The bridge in the video: 23 members from 5 cells, console, optional DFPlayer | Mega, or a 32-bit board other than the ESP8266; CI's build for the Nano Every includes it too |
| [`SimulatedDemo`](examples/SimulatedDemo/SimulatedDemo.ino) | No sensors: plays a scripted load so you can see every effect on your LEDs | Uno |
| [`Calibration`](examples/Calibration/Calibration.ino) | Tare, calibrate and store, over serial | Uno |
| [`SelfTest`](examples/SelfTest/SelfTest.ino) | Wiring check for LEDs, buzzer, button and load cells | Uno |
| [`Legacy2021Hardware`](examples/Legacy2021Hardware/Legacy2021Hardware.ino) | The new firmware on the 2021 build's wiring, unchanged, with its LCD | Mega |

## Boards

| Family | Boards in the CI compile job | Notes |
|---|---|---|
| AVR | Uno, Nano, Leonardo, Mega 2560 | The Uno builds every example except `PrattBridge` and `Legacy2021Hardware`, which need a Mega; the Nano and Leonardo also leave out `TwoCellTriangle` |
| megaAVR | Nano Every | |
| Renesas | Uno R4 Minima, Uno R4 WiFi | |
| SAMD21 | Nano 33 IoT, MKR Zero | 3.3 V; no EEPROM, so settings are not kept |
| nRF52840 | Nano 33 BLE | 3.3 V; no EEPROM |
| ESP32 | ESP32, ESP32-S3, ESP32-C3 | 3.3 V |
| ESP8266 | NodeMCU | 3.3 V; pins for three load cells, so no `PrattBridge` |
| RP2040 | Raspberry Pi Pico (both cores) | 3.3 V; no EEPROM with the Arduino mbed core |
| i.MX RT | Teensy 4.0 | 3.3 V |
| STM32 | Nucleo-64 F411RE | 3.3 V |

On a 3.3 V board, a strip powered from 5 V may need a level shifter in its data line ([WIRING.md](docs/WIRING.md#33-v-boards)). Pins, measured flash and RAM, and what "compiled" does and does not mean: [BOARDS.md](docs/BOARDS.md).

## How it works

```text
load cells ──► applied loads ──► force in every member ──► share of capacity ──► light and sound
 (a few)       (least squares)    (direct stiffness)        (virtual limits)
```

The firmware carries a small model of the truss. A unit load at each load point is solved once and stored as an influence matrix, so at run time every member force is a few multiplications; that is how an 8-bit board does this fifty times a second. A snap removes the member from the model and solves again; if too few members are left to hold every joint, or the stiffness matrix can no longer be factorised, what is left is a mechanism, and that is the collapse. [THEORY.md](docs/THEORY.md) has the details and a worked example.

## Documentation

| | |
|---|---|
| [Wiring](docs/WIRING.md) | Load cells, LEDs, buzzer, DFPlayer, LCD; the 2021 pin map |
| [Boards](docs/BOARDS.md) | Default pins, sizes, which sketch fits where |
| [Calibration](docs/CALIBRATION.md) | Tare, scale factors, storing them |
| [First power-up](docs/BRINGUP.md) | A checklist that proves one thing at a time |
| [Troubleshooting](docs/TROUBLESHOOTING.md) | Symptom, cause, fix |
| [Behaviour](docs/BEHAVIOUR.md) | Every light and sound effect, and the settings behind it |
| [Theory](docs/THEORY.md) | The structural model inside the firmware |
| [API](docs/API.md) | The library reference |
| [Serial console](docs/SERIAL_CONSOLE.md) | Commands and the telemetry stream |
| [Sound](docs/SOUND.md) | The sample pack, the DFPlayer card, making your own |
| [Simulator](docs/SIMULATOR.md) | Running it, what is real in it, rendering the film |
| [Architecture](docs/ARCHITECTURE.md) | How the code is organised, and how to extend it |
| [Tests](tests/README.md) | What is tested and how, and what has not been verified yet |
| [Review](docs/REVIEW.md) | What was wrong with the 2020 and 2021 code and with the first development build of version 3, and what was done about it |
| [Ideas](docs/IDEAS.md) | Where this could go next |

## Repository layout

```text
src/            the library (core: portable C++; drivers; app; Arduino glue; board profiles)
examples/       sketches
tests/          host unit tests
simulator/      the browser simulator (firmware as WebAssembly, 3D scene)
tools/          sound synthesis, soundtrack mixer, film renderer
extras/         sample pack, AVR parity and timer checks, the original 2020 and 2021 sketches
docs/           documentation and media
```

## History and credits

The Interactive Sculpture Truss began as a CEE capstone project. Chris Larson wrote the first sketch in 2020: one load cell, two LEDs. Omar Waked extended it in 2021 to three load cells, an LCD and a calibration button, with modifications by Evan Snow. Those sketches are preserved in [`extras/legacy`](extras/legacy) exactly as they were, and [REVIEW.md](docs/REVIEW.md) explains what version 3 changed and why.

The legacy sketches include a copy of the HX711 library by Bogdan Necula (MIT). The simulator uses [three.js](https://threejs.org) (MIT), vendored in `simulator/vendor`. Version 3 itself depends only on Adafruit NeoPixel (for addressable strips) and LiquidCrystal (for the optional LCD).

## Contributing

Bug reports, measurements from real hardware and new board profiles are all welcome. See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

[MIT](LICENSE).
