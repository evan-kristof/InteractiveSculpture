# Tests

What is tested, how to run it, and how to add to it. The library's logic is tested on the desktop; a second check runs the same work-out on a simulated ATmega2560 and compares the output with the desktop build; a third measures the buzzer on a simulated Uno and Mega, and `millis()` on the Mega; a fourth checks the browser simulator's WebAssembly module.

## Contents

- [What has been verified, and what has not](#what-has-been-verified-and-what-has-not)
- [Host unit tests](#host-unit-tests)
- [The test framework](#the-test-framework)
- [Fakes](#fakes)
- [What each file covers](#what-each-file-covers)
- [Adding a test](#adding-a-test)
- [AVR parity check](#avr-parity-check)
- [AVR timer check](#avr-timer-check)
- [Simulator smoke test](#simulator-smoke-test)
- [What CI runs](#what-ci-runs)

## What has been verified, and what has not

| Check | Status |
|---|---|
| Host unit tests: 166 test cases (7137 checks), and the 27 truss and solver cases again with the solver built as on 2 KB boards (207 checks) | pass, 0 failures, with GCC 13 under AddressSanitizer and UndefinedBehaviorSanitizer, and with Clang 18 without them (Clang's sanitizer runtime was not installed where they were run; CI's Clang job turns them on). Both builds of the library compile without a warning under `-Werror` with either compiler |
| AVR builds for Uno, Nano, Mega 2560 and Leonardo with avr-gcc | each board's examples build (TwoCellTriangle is too big for the Nano and the Leonardo); local builds with avr-gcc 7.3.0 and the Arduino IDE's flags; sizes in [Boards](../docs/BOARDS.md#measured-sizes) |
| Parity work-out on a simulated ATmega2560 (simavr) | output identical to the desktop build, all 34 lines (the local Mega build, passed with `--elf`) |
| Timer check on a simulated Uno and Mega (simavr) | pass, with the local builds passed with `--uno` and `--mega`: every tone within two edges of the expected count with interrupts off, Timer 1 given back; on the Mega, `millis()` counts 1002 ms in 1002 ms while 230 LEDs are written 50 times a second |
| `millis()` while a long strip is written, on other boards | **not measured**: nothing in the repository measures it on SAMD, STM32, Teensy, Renesas or megaAVR boards, and on several of them the strip library holds interrupts off while it writes |
| Other families (megaAVR, Renesas, SAMD, mbed, ESP32, ESP8266, RP2040, Teensy, STM32) | **not compiled yet**: the CI compile matrix covers them but has not run, so the code written for one family only (the ESP32 critical section and DFPlayer pins, the STM32 EEPROM calls, `BoardStorage::commit()` on the boards that emulate EEPROM in flash) has not been compiled at all |
| WebAssembly module in the browser simulator | built as C++11 from the same sources (45808 bytes) and passes the smoke test |
| [CI workflow](../.github/workflows/ci.yml), 18 boards in the compile matrix | written, **had not yet run on GitHub** at the time of writing |
| A physical sculpture: real load cells, LEDs, DFPlayer, LCD | **not yet done** for version 3; see [First power-up](../docs/BRINGUP.md) |

The tests show that the logic does what it is meant to and that the 8-bit and desktop builds agree. They cannot show that a particular HX711 board, LED strip or supply behaves as the datasheets say. Reports from real hardware are the most useful contribution right now ([CONTRIBUTING](../CONTRIBUTING.md)).

## Host unit tests

Everything outside `src/itruss/arduino` and `src/itruss/boards` is plain C++ with no Arduino dependency, so the sources that run on the boards are compiled here unchanged and exercised on the desktop. You need CMake 3.13 or later and a C++ compiler (CI uses `g++` and `clang++`).

Configure, build and run, from the repository root:

```bash
cmake -S tests -B build/tests
```

```bash
cmake --build build/tests
```

```bash
ctest --test-dir build/tests --output-on-failure
```

`ctest` runs two test programs:

| Program | Cases | What it is |
|---|---|---|
| `itruss_tests` | 166 | every case in `tests/`, against the library as the desktop and the bigger boards build it |
| `itruss_tests_small` | 27 | the cases of `test_truss.cpp` again, against the library built with `ITRUSS_SOLVER_PIVOTING=0`: the solver as the boards with less than 4 KB of RAM (Uno, Nano, Leonardo, Micro) build it, without pivoting ([TrussSolver.h](../src/itruss/core/TrussSolver.h)) |

Running a binary directly shows each case:

```bash
./build/tests/itruss_tests
```

```text
[ ok ] <case name>
[ ok ] <case name>
...

166 test cases, 7137 checks, 0 failed cases
```

Cases register themselves from static constructors, so the order between files follows the link order; within a file it is top to bottom.

A failing case prints `[FAIL] <name> (<n> failed checks)`, preceded by `file:line` and the failed expression for its first eight failures. The exit status is 0 only if every case passed.

### Running a subset

Each binary takes one optional argument and runs only the cases whose name contains it:

```bash
./build/tests/itruss_tests console
```

Test names start with the area they cover (`math8_`, `linalg_`, `text_`, `model_`, `presets_`, `solver_`, `estimator_`, `structure_`, `direct_mode_`, `demo_player_`, `lights_`, `sound_`, `buzzer_`, `dfplayer_`, `loadcell_`, `hx711_`, `settings_`, `console_`, `hardware_`, `lcd_`, `end_to_end_`), so a prefix selects a group.

### Build settings

From [CMakeLists.txt](CMakeLists.txt):

- The library (`itruss`, every `.cpp` under `src/itruss/`) is compiled as C++11 with `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wdouble-promotion -Wfloat-conversion -Wcast-align -Wundef -Werror`.
- The tests (`itruss_tests`, every `.cpp` in `tests/`) are compiled as C++14 with `-Wall -Wextra`. They use the standard library; the library under test does not.
- `itruss_small` is the same library compiled with `ITRUSS_SOLVER_PIVOTING=0`, as C++11 with the same warning flags and `-Werror`; `itruss_tests_small` is `main.cpp` and `test_truss.cpp` linked against it.
- `ITRUSS_SANITIZE` (default `ON`) builds all four with `-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer`, so any undefined behaviour stops the run. Turn it off for a faster build, or where the sanitizer runtime is not available (Clang without it fails at the link, unable to find `libclang_rt.asan`):

```bash
cmake -S tests -B build/tests -DITRUSS_SANITIZE=OFF
```

To pick a compiler, as CI does:

```bash
cmake -S tests -B build/tests -DCMAKE_CXX_COMPILER=clang++
```

## The test framework

[mini_test.h](mini_test.h) is a harness in one header, so the suite needs nothing but a compiler. [main.cpp](main.cpp) calls `mini_test::runAll(argc, argv)`.

| Macro | Checks |
|---|---|
| `TEST(name)` | defines and registers a test case; `name` must be a valid identifier |
| `CHECK(condition)` | `condition` is true |
| `CHECK_EQ(actual, expected)` | equal after conversion to `long long`; prints both values on failure |
| `CHECK_NEAR(actual, expected, tolerance)` | `fabs(actual - expected) <= tolerance`, compared as `double` |

A failed check records the failure and the case carries on, so one run shows every broken expectation (only the first eight per case are printed). Within a file, cases run from top to bottom.

## Fakes

[fakes.h](fakes.h) holds the test doubles, all in namespace `fakes`. Each implements one of the library's interfaces.

| Fake | Implements | What it does |
|---|---|---|
| `PixelBuffer` | `PixelSink` | an RGB buffer; counts `show()` and `scaleAll()` calls; `r()`, `g()`, `b()`, `sum()`, `sumChannel()` for assertions |
| `AudioLog` | `AudioSink` | records every `play()` (sound, intensity, place) and counts `update()` calls; `count(sound)` |
| `EventLog` | `EventListener` | records every event with its time; `count(type)`, `first(type)` |
| `TextBuffer` | `TextPort` | `type()` queues input for the console, `take()` returns and clears its output |
| `CharGrid` | `CharDisplay` | a 2 × 20 character grid for the LCD tests; `line(row, columns)`, counts writes |
| `MemoryStorage` | `Storage` | 512 bytes initialised to 0xFF, like an erased EEPROM; counts writes and commits; with `failCommit` set, `commit()` reports a write the medium refused |
| `ByteLog` | `ByteSink` | records each `writeBytes()` call as a frame (DFPlayer tests) |
| `ToneLog` | `ToneOutput` | records every tone and every silence (buzzer tests) |
| `Hx711Chip` | | behavioural model of one HX711, below |
| `SimBoard` | `Hal` | a simulated board, below |

### The HX711 model

`Hx711Chip` follows the datasheet: a conversion completes every `periodUs` (default 100000, 10 samples per second; the first result 400 ms after power-up), DOUT goes low until it is read, each rising clock edge shifts out the next bit MSB first, 1 to 3 extra pulses after the 24 data bits select the next gain, and a clock held high for more than 60 microseconds powers the chip down. Set `value` (24-bit signed), `noise` (deterministic pseudo-noise, plus or minus counts) or `connected = false` to drive it.

It also counts protocol violations, so tests can assert that the driver never commits one: `clockedWhileBusy` (pulses while a conversion was running), `longPulses` (clock high above 50 microseconds), `shortPulses` (below 1 microsecond), `powerCycles` (accidental power-downs). `conversionsRead` and `lastPulseCount` show what the driver actually read.

### The simulated board

`SimBoard` wires pins to chips with `attach(chip, dataPin, clockPin)`; several chips can share a clock pin. It keeps a microsecond clock (`nowUs`, `millis()`, `advanceMs()`) that advances by `pinOpCostUs` on every pin read or write (4 by default, roughly a `digitalWrite()` on a 16 MHz AVR) and by the requested amount in `delayMicros()`. It measures critical sections: `maxCriticalUs` is the longest stretch with interrupts "off", and `unbalancedCritical` counts `exitCritical()` calls without a matching `enterCritical()`. `hx711_timing_holds_on_slow_and_fast_processors` runs the driver with pin costs of 4, 1 and 0 microseconds and requires no violations and critical sections of at most 10 microseconds.

## What each file covers

| File | Cases | Covers |
|---|---|---|
| [test_math.cpp](test_math.cpp) | 16 | fixed-point helpers (`scale8`, saturating arithmetic, `lerp8`, `sin8`, easing, gamma and its inverse `sqrt8`, `unitToU8`, `hash8`, `Rng`), the packed Cholesky solver with and without pivoting, number formatting and parsing (`text::formatFixed`, `text::parseFloat`, `text::matchWord`) |
| [test_truss.cpp](test_truss.cpp) | 27 | `TrussModel` input checks and the slenderness rule; preset sizes and determinacy, and presets that do not fit; the solver against hand calculations (equilateral triangle, the 2021 configuration factors, Pratt by the method of sections, Warren by the method of joints, Howe diagonals in compression); equilibrium of every preset; mechanisms and missing supports, and the mechanism verdict against a double-precision reference on every preset family from 2 to 30 panels, intact and with one or two members removed, with equal and with mixed (up to 17 : 1) member rigidities (up to 8 panels in `itruss_tests_small`); members of very different rigidities (a third of them 100 times stiffer than the rest: every verdict right; at 1000 : 1 the pivoted solver takes some large sound bridges for mechanisms, but never a mechanism for a structure); pivoting leaves forces and displacements unchanged; broken members; descriptions that name a sensor that does not exist or leave no joint free; the force estimator with two cells, redundant cells, hanger cells, unobservable layouts, duplicated sensors and lost sensors |
| [test_structure.cpp](test_structure.cpp) | 36 | the failure state machine: boot and rest, phase hysteresis, a knock versus a sustained overload, instant snaps, rupture versus buckling, collapse of a determinate truss, load rerouting in a redundant one, self-heal and the hold-off after it, partial damage, manual heal, touch and rest events, snapping switched off, members without limits, the alarm, `snapMember()`, a member broken by hand that heals, smoothing time constant, the `millis()` rollover, snapping after 2^31 ms without a heal; sensor faults during a heal, on a wreck (which is not collapsed again when the fault clears), in the very tick a member breaks, and commands during a fault; a heal that ends under load; readings that are not numbers; a triangle with one load point and one load cell; a preset that does not fit; direct mode; the demo player in model and direct mode |
| [test_light_sound.cpp](test_light_sound.cpp) | 36 | the light engine for every state: rest glow, tension and compression colours, brightness with load, flow direction, warning pulse, snap, collapse, heal, the power limiter, the boot sweep, frame rate, reversed segments, fault, alarm and feedback flash, the resting wave, brightness and gamma, custom palettes; the three-flashes-a-second limit, measured on every member and on the whole strip (members of 1, 2, 3, 5, 8, 12 and 30 LEDs, every palette, with and without gamma, and the 23-member bridge), with pushes that rise past the limit at four rates and four shares of the load, with and without a current limit, an alarm raised just after a collapse, and the bridge at 1.5 A and 6 A; light that travels along a member gliding from LED to LED; the sound engine (event mapping, creaks, muting, rate limits, the touch chime); `ToneSequencer` patterns and priorities; `DfPlayer` frames, timing, its one-voice policy, set-up commands that are never lost, busy time counted from when a sample starts, the alarm played to its end, long silences and the clock wrapping |
| [test_hardware.cpp](test_hardware.cpp) | 51 | `LoadCell` (conversion, spike rejection, smoothing, tare, calibration sign, railed, frozen and missing signals, overload hysteresis, zero tracking, and that a slow push cannot lead it away; a tare asked for while the cell is out; a tare cut short by a fault); `Hx711Bank` against the chip model (bit-exact reads, gain selection, missing and dead amplifiers, shared and separate clocks, the first conversions after power-up, an amplifier that comes back after a dropout (settled as after power-up at every gain), a flaky amplifier on a shared clock, timing on slow and fast processors, power-down); `LoadCellArray`; `Settings` (round trip, blank, corrupt or foreign records, a sketch that writes only the parts it owns, parts that were never saved, a medium that does not keep them, a flash that refuses the write in `commit()`, `load()` saying whether it applied anything, EEPROM wear); every console command, whole-number arguments, the telemetry stream (one valid JSON object per line whatever happens, and never waiting for a slow port, drained at the pace of 115200 baud and at four slower ones), `watch` and line editing; the hardware alarm while a demo plays; the LCD readout; and one end-to-end case from simulated load cells to pixels and sound |

The console cases in `test_hardware.cpp` drive a complete sculpture through `fakes::TextBuffer` (the slow-port case through a port with a 64-byte send buffer) and are the reference for the exchanges shown in [Serial console](../docs/SERIAL_CONSOLE.md).

## Adding a test

Add a `TEST()` to the file for the area, or create a new `tests/test_<area>.cpp`: the CMake glob picks up new files when the build is reconfigured. Include the library, the fakes you need and the harness:

```cpp
#include "InteractiveTruss.h"
#include "fakes.h"
#include "mini_test.h"

using namespace itruss;

TEST(structure_rafters_buckle_under_a_heavy_apex_load) {
  Sculpture<3, 3, 2, 2> s;
  presets::equilateralTriangle(s.truss(), 0.5f);
  s.truss().setCapacityAll(20.0f, 10.0f);
  CHECK_EQ(s.begin(0), kConfigOk);
  fakes::EventLog log;
  s.structure().addListener(&log);

  // 20 lb straight down on the apex: each rafter carries about -11.5 lb, above its 10 lb limit.
  const float loads[2] = {20.0f, 0.0f};
  for (uint32_t t = 0; t <= 1000; t += 10) {
    s.structure().injectLoads(loads);
    s.update(t);
  }

  const fakes::EventLog::Entry* snap = log.first(kEventSnap);
  CHECK(snap != nullptr);
  if (snap != nullptr) CHECK_EQ(snap->value, kFailBuckle);
  CHECK_EQ(s.structure().state(), kStateCollapsed);  // a triangle has no spare members
}
```

Points to follow:

- Drive time yourself. Every library call takes `nowMs`; step it in a loop as above, or use `SimBoard::advanceMs()` with the drivers. Never sleep.
- Prefer behaviour over internals: check events, states, pixels and sounds, as the existing cases do.
- Name the case for what it proves, starting with the area prefix.
- A bug fix comes with the test that would have caught it ([CONTRIBUTING](../CONTRIBUTING.md#rules-the-code-follows)).
- If the change touches fixed-point code or anything that might behave differently with a 16-bit `int`, run the [parity check](#avr-parity-check) as well.
- If it touches the buzzer or `NeoPixelSink` in `src/itruss/arduino`, run the [timer check](#avr-timer-check).

## AVR parity check

The host tests cannot see what only goes wrong on an 8-bit AVR: a 16-bit `int` silently overflowing in fixed-point code, or the software floating-point library rounding differently. [extras/avr-parity](../extras/avr-parity) closes that gap.

- [Parity/parity.h](../extras/avr-parity/Parity/parity.h) is one deterministic work-out of the library that prints what it finds: CRCs of the fixed-point curves (`sin8`, `tri8`, `ease8`, `easeOut8`, `gamma8`) over all 256 inputs, of the blend and hash functions over a grid of inputs and of 200 `Rng` draws; a few formatted numbers; the triangle's influence matrix and a two-cell load estimate; a full show on the triangle (load, overload, collapse, release, heal) with frame counts, pixel sums, states and every event except warnings; and the cross-braced Pratt bridge with five hanger sensors, with the estimator in the loop. It ends with `done`.
- [host_main.cpp](../extras/avr-parity/host_main.cpp) runs it on the desktop, writing to stdout.
- [Parity/Parity.ino](../extras/avr-parity/Parity/Parity.ino) runs it on a board at 115200 baud, then sleeps with interrupts off, which tells simavr the program has finished.
- [run.py](../extras/avr-parity/run.py) builds the desktop version (all of `src/`, `-std=c++11 -O1`), builds the sketch with arduino-cli for `arduino:avr:mega`, runs the `.elf` in simavr as an ATmega2560 at 16 MHz, and compares the two transcripts line by line and token by token. Integers and words must match exactly; a decimal number may differ by at most 1.5 units of its last printed digit. It prints `PASS: atmega2560 and the desktop build agree` and exits 0, or lists each line that differs and exits 1.

It needs Python 3, a C++ compiler (`c++`, `g++` or `clang++`), simavr, and arduino-cli with the `arduino:avr` core. On Debian or Ubuntu, as CI installs them (arduino-cli itself comes from its own installer, or `arduino/setup-arduino-cli` in CI):

```bash
sudo apt-get install -y --no-install-recommends simavr
```

```bash
arduino-cli core update-index
```

```bash
arduino-cli core install arduino:avr
```

Then, from the repository root:

```bash
python3 extras/avr-parity/run.py
```

| Option | Default | Use |
|---|---|---|
| `--elf PATH` | build with arduino-cli | use a prebuilt AVR binary of `Parity.ino` instead |
| `--fqbn` | `arduino:avr:mega` | board to build for |
| `--mcu` | `atmega2560` | simavr core to run it on |
| `--timeout` | `300` | seconds to give the simulator |

`Parity.ino` can also be uploaded to a physical Mega 2560, to compare a real board's output by hand; that has not been done.

## AVR timer check

Two parts of the Arduino glue reach into an AVR's timers, and neither the host tests nor the parity check can see them: `Buzzer<pin>` lets Timer 1 make the tone, and `NeoPixelSink` on a Mega puts back the time that `millis()` loses while a long strip is written with interrupts off. [extras/avr-timers](../extras/avr-timers) measures both in simavr.

- [TimerCheck/TimerCheck.ino](../extras/avr-timers/TimerCheck/TimerCheck.ino) plays 1000, 440, 5200 and 60 Hz on Timer 1's output pin (9 on the Uno, 11 on the Mega) and counts the edges on that pin for 98 ms with interrupts off the whole time, so that only the timer can be making the tone. It then checks that Timer 1's settings are as it found them and that the pin is quiet. On the Mega it also writes 50 frames to a strip of 230 LEDs, one every 20 ms, and compares `millis()` with Timer 3 running as a reference clock. It prints its findings at 115200 baud and stops the simulated CPU.
- [run.py](../extras/avr-timers/run.py) builds the sketch with arduino-cli for `arduino:avr:uno` and `arduino:avr:mega`, runs each `.elf` in simavr at 16 MHz and judges the output: each tone within two edges of the expected count, Timer 1 given back, the pin silent afterwards, and on the Mega `millis()` within 1 % (plus 2 ms) of the simulated time. It prints `ok` or `FAIL` for each check, then `PASS` and exits 0, or the number of failed checks and exits 1.

It needs Python 3, simavr, and arduino-cli with the `arduino:avr` core, installed as for the parity check, and the Adafruit NeoPixel library:

```bash
arduino-cli lib install "Adafruit NeoPixel"
```

Then, from the repository root:

```bash
python3 extras/avr-timers/run.py
```

| Option | Default | Use |
|---|---|---|
| `--uno PATH` | build with arduino-cli | use a prebuilt `TimerCheck` binary for `arduino:avr:uno` instead |
| `--mega PATH` | build with arduino-cli | use a prebuilt `TimerCheck` binary for `arduino:avr:mega` instead |

Like the parity check, it has not been run on a physical board.

## Simulator smoke test

[simulator/wasm/smoke.mjs](../simulator/wasm/smoke.mjs) loads `itruss_sim.wasm` in Node.js the way the page does, without a browser, and checks that:

- the module imports nothing;
- every built-in sculpture starts without a configuration error;
- the cross-braced Pratt bridge has 12 joints, 23 members and 5 load points and comes to rest;
- a load of 12 on the middle load point wakes it up, is recovered from the simulated load cells to within 0.3, lights the LEDs at least three times brighter than at rest, produces events and an LCD line, and breaks nothing;
- the bottom chord is in tension and the top chord in compression;
- the same load on a much weaker bridge snaps members until it collapses;
- with the load removed it heals and comes back to rest.

```bash
node simulator/wasm/smoke.mjs
```

It prints `simulator module ok: ...` on success; any failed assertion stops it with a non-zero exit. After changing anything in `src/` or `sim_api.cpp`, rebuild the module and run it again. The module is built as C++11, like the boards; the build needs clang with the wasm32 target, lld and wasi-libc (Debian or Ubuntu: `clang lld wasi-libc libclang-rt-18-dev-wasm32`):

```bash
simulator/wasm/build.sh
```

The built module is committed, so commit the rebuilt one with your change ([CONTRIBUTING](../CONTRIBUTING.md#before-you-open-a-pull-request)).

## What CI runs

[.github/workflows/ci.yml](../.github/workflows/ci.yml) runs on pushes to `master`, on pull requests and by hand. At the time of writing it had not yet run on GitHub.

| Job | What it does |
|---|---|
| `unit-tests` | the host unit tests above, both programs, with `g++` and with `clang++` (sanitizers on, the default) |
| `avr-parity` | installs simavr, the `arduino:avr` core and the Adafruit NeoPixel library, runs `python3 extras/avr-parity/run.py`, then `python3 extras/avr-timers/run.py` |
| `simulator` | smoke-tests the committed module, installs the WebAssembly toolchain, rebuilds the module from `src/` and smoke-tests that too; then syntax-checks the simulator, render and audio scripts (`node --check`, `python3 -m py_compile`, `bash -n`) |
| `lint` | `arduino/arduino-lint-action` with project type `library` and compliance `specification` |
| `compile` | compiles the examples for 18 boards with `arduino/compile-sketches`: Uno, Nano, Leonardo, Mega 2560, Nano Every, Uno R4 Minima, Uno R4 WiFi, Nano 33 IoT, MKR Zero, Nano 33 BLE, ESP32, ESP32-S3, ESP32-C3, ESP8266 NodeMCU, Raspberry Pi Pico (Earle Philhower core), Raspberry Pi Pico (Arduino mbed core), Teensy 4.0, STM32 Nucleo-64 F411RE |
| `compile-options` | PrattBridge with `-DUSE_DFPLAYER=1` on the Mega, the ESP32 and the ESP32-S3; ClassicTriangle with `-DITRUSS_BUZZER_USE_TONE` and with `-DUSE_SETTINGS=0` on the Uno; ClassicTriangle and TwoCellTriangle with `-DUSE_CONSOLE=0` on the Mega |
| `platformio` | builds SimulatedDemo with PlatformIO for `uno`, `megaatmega2560`, `esp32dev` and `pico` |

Which examples the `compile` job builds depends on the board:

| Set | Boards | Examples |
|---|---|---|
| small | Uno, ESP8266 NodeMCU | Minimal, ClassicTriangle, TwoCellTriangle, SimulatedDemo, Calibration, SelfTest. The ESP8266 has pins for three load cells, too few for PrattBridge |
| lean | Nano, Leonardo | the small set without TwoCellTriangle, which does not fit: on an Uno it takes 31434 B of flash, 714 B more than the Nano's 30720 B, and on the Leonardo it takes 34438 B, 5766 B more than the 28672 B there |
| all | Mega 2560 | every example, including PrattBridge and Legacy2021Hardware |
| big | all other boards | the small set plus PrattBridge. None of these boards has been compiled for yet (CI has not run). Whether PrattBridge fits the Nano Every is for CI to show: its Mega build is 48824 B, and the ATmega4809 has 49152 B |
