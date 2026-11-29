# Architecture

How the source is organised, what one pass of `loop()` does, the rules the code follows and why, and where to plug in new hardware. Read it before changing anything under [`src/`](../src); for the public API see [API](API.md), for the maths [Theory](THEORY.md).

## Contents

- [Layers](#layers)
- [One `update()`](#one-update)
- [The solver](#the-solver)
- [Design rules](#design-rules)
- [Extending it](#extending-it)
- [The simulator](#the-simulator)
- [How it is tested](#how-it-is-tested)

## Layers

```text
src/
  InteractiveTruss.h     umbrella header: the only include a sketch needs
  itruss/
    core/       portable C++11: the truss, the solver, the failure state machine,
                the light and sound engines. No Arduino.h, no hardware.
    drivers/    hardware protocols (HX711, load-cell filtering, buzzer patterns,
                DFPlayer frames), written against the Hal interface
    app/        console, settings, LCD readout, text formatting
    arduino/    thin glue to the Arduino API (pins, tone() and Timer 1, Stream, EEPROM, LCD,
                NeoPixel)
    boards/     suggested pin numbers per board family
```

| Layer | Files | May include | Arduino.h |
|---|---|---|---|
| core | [`Platform.h`](../src/itruss/core/Platform.h), [`Math8.h`](../src/itruss/core/Math8.h), [`Linalg`](../src/itruss/core/Linalg.h), [`TrussModel`](../src/itruss/core/TrussModel.h), [`TrussSolver`](../src/itruss/core/TrussSolver.h), [`ForceEstimator`](../src/itruss/core/ForceEstimator.h), [`Structure`](../src/itruss/core/Structure.h), [`LightEngine`](../src/itruss/core/LightEngine.h), [`SoundEngine`](../src/itruss/core/SoundEngine.h), [`DemoPlayer`](../src/itruss/core/DemoPlayer.h), [`Presets`](../src/itruss/core/Presets.h), [`SensorArray.h`](../src/itruss/core/SensorArray.h), [`Sculpture.h`](../src/itruss/core/Sculpture.h) | core only | no |
| drivers | [`Hal.h`](../src/itruss/drivers/Hal.h), [`Hx711Bank`](../src/itruss/drivers/Hx711Bank.h), [`LoadCell`](../src/itruss/drivers/LoadCell.h), [`LoadCellArray`](../src/itruss/drivers/LoadCellArray.h), [`ToneSequencer`](../src/itruss/drivers/ToneSequencer.h), [`DfPlayer`](../src/itruss/drivers/DfPlayer.h) | core, drivers | no |
| app | [`Console`](../src/itruss/app/Console.h), [`Settings`](../src/itruss/app/Settings.h), [`StatusDisplay`](../src/itruss/app/StatusDisplay.h), [`Text`](../src/itruss/app/Text.h) | core, drivers, app | no |
| arduino | [`ArduinoHal.h`](../src/itruss/arduino/ArduinoHal.h), [`Pixels.h`](../src/itruss/arduino/Pixels.h), [`Peripherals.h`](../src/itruss/arduino/Peripherals.h) | everything | yes |
| boards | [`BoardProfile.h`](../src/itruss/boards/BoardProfile.h) | nothing from the library | yes |

**core** is the sculpture itself. `TrussModel` holds geometry, supports, capacities and load points; `TrussSolver` turns it into an influence matrix (member force per unit load); `ForceEstimator` turns a few sensor readings into the applied loads; `Structure` runs all of that every tick and adds the failure state machine; `LightEngine` and `SoundEngine` listen to `Structure` and render it. `Sculpture<>` owns the memory and wires the parts together.

**drivers** speak to chips. They reach the board only through `Hal` (pins, a microsecond delay, a critical section), `ToneOutput` and `ByteSink`, all in [`Hal.h`](../src/itruss/drivers/Hal.h). `LoadCellArray` packages HX711 amplifiers and `LoadCell` filters as a `SensorArray`; `ToneSequencer` and `DfPlayer` are `AudioSink`s.

**app** is what a person talks to: the serial [console](SERIAL_CONSOLE.md), the EEPROM record, the LCD. It talks through `TextPort`, `Storage` and `CharDisplay`.

**arduino** implements those interfaces with the Arduino API: `ArduinoHal`, `TonePin` and `BuzzerAudio`, `FixedTonePin<Pin>` and `Buzzer<Pin>`, `StreamPort` (a `TextPort` and a `ByteSink` over any `Stream`), `PushButton`, `NeoPixelSink<Strip>`, `DiscreteLedSink` and `DiscreteLeds<Count>`, `LcdDisplay<Lcd>`, `BoardStorage`. In four places it reaches past the portable API, each behind a test of the board:

| Where | What | Why |
|---|---|---|
| `FixedTonePin<Pin>` (`Buzzer<Pin>`) on ATmega328P, 168, 32U4 (pin 9), 2560 and 1280 (pin 11) | Timer 1's registers | the timer makes the tone with no interrupt routine, so the tone stays clean while a strip is written |
| `NeoPixelSink::show()` on ATmega2560 and 1280 (`ITRUSS_FIX_MILLIS`) | the AVR core's `timer0_millis` | gives `millis()` back the time it lost while the strip held interrupts off |
| `ArduinoHal` on the ESP32 | a FreeRTOS critical section (`portENTER_CRITICAL`) | `noInterrupts()` did nothing there before version 2 of the core |
| `BoardStorage` on STM32 | the core's buffered EEPROM calls | its `EEPROM.write()` erases a flash sector for every byte |

These headers compile only when `ARDUINO` is defined; [`InteractiveTruss.h`](../src/InteractiveTruss.h) includes them, and `BoardProfile.h`, only then.

**boards** gives each board family its default wiring. Every family sets `ITRUSS_DEFAULT_*` values, and the names a sketch reads are derived from them at the end of the file unless the sketch defined them first: the pins `ITRUSS_PIN_PIXELS`, `ITRUSS_PIN_BUZZER`, `ITRUSS_PIN_BUTTON`, `ITRUSS_PIN_HX_CLOCK`, `ITRUSS_PIN_HX_DATA` (and `ITRUSS_PIN_DF_TX`, `ITRUSS_PIN_DF_RX` on the ESP32 family), and two flags, `ITRUSS_LOGIC_3V3` and `ITRUSS_BOARD_BIG`. It also has `ITRUSS_BOARD_NAME` and the `ITRUSS_REQUIRE_HX_PINS` check. The library never reads these; only the examples do. See [Boards](BOARDS.md) and [Pins and build options](API.md#pins-and-build-options).

The dependency only runs one way. Nothing in core includes drivers, app or arduino, which is why everything except `arduino/` and `boards/` builds on a desktop and in the unit tests, and why the core can be built as WebAssembly.

## One `update()`

A sketch's `loop()` calls `sculpture.update(millis())` and, if it has them, `console.update(now)` and `statusDisplay.update(sculpture.structure(), now)`. This is what happens inside, in order ([Sculpture.h](../src/itruss/core/Sculpture.h), [Structure.cpp](../src/itruss/core/Structure.cpp)):

```mermaid
flowchart TD
    start["loop(): now = millis()"] --> poll

    subgraph sensors["every call: sensors"]
        poll["SensorArray::poll(now)<br/>LoadCellArrayBase: Hx711Bank::poll reads a clock group<br/>once every amplifier in good standing has a conversion waiting"]
        poll --> cell["LoadCell::addSample(raw, now)<br/>median of three, smoothing, tare, zero tracking, fault and overload checks"]
        cell --> set["unless loads are injected: Structure::setSensor(i, force, valid)<br/>always: Structure::setSensorAlarm(overloaded())"]
    end

    set --> tick{"tickMs (10 ms)<br/>since last tick?"}

    subgraph structure["every tick: Structure::update(now)"]
        refresh["a sensor changed validity:<br/>refreshHook_ rebuilds the estimator,<br/>enters or leaves kStateFault"]
        refresh --> targets["computeTargets()<br/>model mode, targetsHook_: ForceEstimator::estimateLoads,<br/>then TrussSolver::memberForces<br/>direct mode: member i = sensor i"]
        targets --> alarm["alarm on while setAlarm() or setSensorAlarm() is set"]
        alarm --> step["stepMember() for each member<br/>smoothing (smoothingMs), utilization = abs(force) / capacity,<br/>phase ok / warning / critical, snap after snapDwellMs<br/>or at once above instantSnapRatio"]
        step --> resolve["after a snap: resolveHook_ re-solves without the broken members;<br/>a mechanism = kStateCollapsed (see The solver)<br/>direct mode: collapse after directCollapseCount snaps"]
        resolve --> fsm["state machine<br/>rest, active, collapsed, healing, fault;<br/>auto-heal after healDelayMs of quiet"]
    end

    tick -- yes --> refresh
    fsm --> sound["SoundEngine::update(structure, now)<br/>creaks; AudioSink::update(now)"]
    tick -- no --> lights
    sound --> lights["every call: LightEngine::update(structure, now)<br/>renders a frame if frameMs (20 ms) has passed:<br/>clear, draw, power limit (scaleAll), show"]

    fsm -. "events: touch, warning, snap, collapse, heal ..." .-> listeners["EventListener::onEvent()<br/>LightEngine, SoundEngine, Console<br/>(up to 4 listeners)"]

    lights --> console["sketch: Console::update(now)<br/>reads up to 32 bytes, runs a finished line,<br/>sends telemetry while the port has room (writeRoom()),<br/>watch lines when due"]
    console --> lcd["sketch: StatusDisplay::update(structure, now)<br/>redraws changed characters, every 200 ms at most"]
```

Points worth knowing:

- **Events are synchronous.** `Structure::emit()` calls every registered `EventListener::onEvent()` before returning. `Sculpture<>` registers its `LightEngine` and `SoundEngine` in its constructor; `Console::begin()` registers the console. `Structure::addListener()` accepts four. A sensor that changes validity raises its event inside `setSensor()`, stamped with the time of the last `update()`.
- **Three rates.** Sensors are polled on every call, the structure is recomputed every `tickMs` (default 10 ms, `Sculpture::setTickMs()`), and a light frame is drawn every `LightConfig::frameMs` (default 20 ms). The structure's time step is capped at 250 ms, so a stalled loop does not produce one huge jump.
- **Injection replaces the sensors' readings, not their alarm.** When `Structure::injectLoads()` or `injectMemberForces()` has been called (`DemoPlayer`, the tests, the parity check), `Sculpture::update()` still polls the sensors but does not pass their readings on. It does pass on their overload flag (`setSensorAlarm()`), so a visitor who overloads a cell during a demo still sets the alarm off. The sketch has its own input, `setAlarm()`, and the alarm is on while either is set.
- **Nothing that is not a number gets in.** A sensor reading or an injected value that is NaN or infinite is taken as zero (a sensor reading also marks the sensor as faulted). The force smoothing feeds on its own output, so if its value is ever not a number it starts again from the target.
- **Time is wrap-safe.** Times are compared as differences, unsigned or signed, and a difference survives the `millis()` rollover after about 49.7 days. Most waits are kept as a start time and a duration and tested with an unsigned difference, `(uint32_t)(nowMs - since) >= durationMs`: the hold-off after a heal, the DFPlayer's command spacing and busy time, among others. After a collapse, the demo player keeps the pause before its next step as a time ahead, `nowMs + pauseMs`, and tests it with a signed difference, which is right for any pause shorter than 2^31 ms (24.9 days). Tests: `structure_survives_the_millis_rollover`, `structure_still_snaps_after_a_month_without_a_heal` and `dfplayer_is_not_confused_by_a_long_silence_or_the_clock_wrapping`. The console's time stamps are printed unsigned.

The clocks in one place:

| What | Time | Where |
|---|---|---|
| structure tick | 10 ms (`Sculpture::setTickMs()`); a step counts at most 250 ms | [Sculpture.h](../src/itruss/core/Sculpture.h), [Structure.cpp](../src/itruss/core/Structure.cpp) |
| light frame | 20 ms (`LightConfig::frameMs`) | [LightEngine.h](../src/itruss/core/LightEngine.h) |
| HX711 clock pulse | 1 µs, in a critical section | [Hx711Bank.cpp](../src/itruss/drivers/Hx711Bank.cpp) |
| amplifier late, no longer waited for | 250 ms without a conversion, once it has delivered its first; before that, its group waits for it up to the 600 ms timeout. Back after 3 conversions in a row (5 at gain 64 or 32) | [Hx711Bank.cpp](../src/itruss/drivers/Hx711Bank.cpp) |
| amplifier missing | 600 ms (`Hx711Bank::setTimeoutMs()`) | [Hx711Bank.h](../src/itruss/drivers/Hx711Bank.h) |
| zero tracking | after `holdMs` (4000 ms) of quiet; time constant 60 s | [LoadCell.cpp](../src/itruss/drivers/LoadCell.cpp) |
| telemetry line | every `stream` period, 20 ms at the shortest, and only once the last line has gone | [Console.cpp](../src/itruss/app/Console.cpp) |
| `watch` line | 400 ms | [Console.cpp](../src/itruss/app/Console.cpp) |
| LCD refresh | 200 ms at most often (`StatusDisplay::setRefreshMs()`) | [StatusDisplay.h](../src/itruss/app/StatusDisplay.h) |
| DFPlayer | 1.5 s after `begin()` before the first command; commands 60 ms apart | [DfPlayer.cpp](../src/itruss/drivers/DfPlayer.cpp) |
| software dimming | counted in steps of 16 µs; a pause of more than 16 ms counts as 16 ms | [Pixels.h](../src/itruss/arduino/Pixels.h) |
| collapse on show, hold-off after a heal | at least 2.5 s; 0.6 s after the heal ends | [Structure.cpp](../src/itruss/core/Structure.cpp) |

## The solver

[`TrussSolver`](../src/itruss/core/TrussSolver.cpp) is a direct-stiffness solver. `solve(model, brokenBits)` runs in `begin()`, again after every snap without the broken members (`resolveHook_`), after a heal, and when a sensor comes or goes (`refreshHook_` solves the intact truss for the estimator, then the damaged one again). Each run:

1. Numbers the free degrees of freedom: two per joint, less the restrained ones. If none is free the result is `kSolveEmpty` (`begin()` reports `kConfigEmpty`); with more than 120 joints, or arrays that are too small, `kSolveNoWorkspace` (`kConfigNoMemory`).
2. Counts. A planar truss needs at least 2 × joints intact members and support restraints; with fewer it is a mechanism (`kSolveUnstable`) whatever the arithmetic says. The count is exact, and it settles every single snap in a statically determinate truss.
3. Assembles the free-free block of the stiffness matrix, member by member, as a packed lower triangle: f(f + 1) / 2 floats for f free degrees of freedom.
4. Factorises it (Cholesky, `linalg::choleskyFactor()`). A diagonal that falls below a threshold times the largest stiffness term means the matrix is singular: what is left is a mechanism (`kSolveUnstable`), which during the show is a collapse.
5. Solves once per load point. Each solution gives a column of the member influence matrix (member force per unit load) and, with `Displacements`, of the joint influence matrix.

After that, `memberForces()` is one matrix-vector product per tick.

### Telling a mechanism from a structure

Enough bars is not the same as bars in the right places (a braced panel next to an unbraced one), so after the count the factorisation has the last word, and it has to get it right in 32-bit floats. [Linalg.h](../src/itruss/core/Linalg.h) explains the difficulty: without pivoting, the round-off left on the pivot of a singular matrix grows with its size until it is as large as the smallest pivot of a sound one. With pivoting, where the largest remaining diagonal is eliminated next, the two stay an order of magnitude apart. Before the solver pivoted, it called a bridge of eight panels or more "stable" with its top chord gone.

| `ITRUSS_SOLVER_PIVOTING` | Factorisation | Singular below | Default on |
|---|---|---|---|
| 1 | with diagonal pivoting | max(1e-6, 3e-8 × f) of the largest stiffness term | all other boards |
| 0 | plain | 1e-4 of the largest stiffness term | AVR boards with less than 4 KB of RAM (`RAMEND < 0x1000`: Uno, Nano, Leonardo, Micro) |

With pivoting, the round-off on the pivot of a true mechanism is about 0.2 × f × 6e-8 of the largest stiffness term, while the smallest pivot of a sound truss stays well above it: 5e-4 for a 12-panel bridge, 5e-5 for a 30-panel one. The threshold sits between the two and follows the round-off up with f ([TrussSolver.cpp](../src/itruss/core/TrussSolver.cpp)). Pivoting costs about 520 bytes of flash on an AVR: 520 in TwoCellTriangle on an Uno or a Mega, 526 in PrattBridge. The small AVR boards cannot hold a truss big enough to need it, so they leave it out. The macro is read where the solver is compiled, so it has to be set for the whole build ([Pins and build options](API.md#pins-and-build-options)).

The test `solver_tells_a_mechanism_from_a_structure_at_every_size` ([test_truss.cpp](../tests/test_truss.cpp)) compares the solver's verdict with a reference worked out in double precision with full pivoting. It takes the Warren preset and the Pratt and Howe presets with and without cross-bracing, at 2 to 8, 10, 12, 16, 20, 24 and 30 panels (Pratt and Howe at the even sizes from 4), with equal and with mixed member rigidities (up to 17 : 1). On each it tries the intact truss, each member removed, and each pair of members one or two apart in the numbering: from every member up to 12 panels, from every third member up to 20 and every seventh above. Every verdict must be right. The test runs twice: in `itruss_tests`, built as for most boards, and in `itruss_tests_small`, without pivoting, on the sizes up to 8 panels (17 joints at most). `solver_pivoting_does_not_change_the_answers` checks that forces and displacements still come out in equilibrium and symmetric after the reordering.

How far apart may the members' rigidities be? `solver_copes_with_members_of_very_different_sections` runs the same cases with a third of the members 100 times stiffer than the rest, and every verdict is right at every size: 2 to 30 panels with pivoting, 2 to 8 without. Beyond that, 32-bit floats start to lose the difference between a mechanism and a structure, and the bigger the truss, the sooner. With pivoting, over the same 3584 cases:

| Rigidities | Wrong verdicts | Which trusses |
|---|---|---|
| up to 100 : 1 | 0 | none; this row is the test |
| 150 : 1 | 2 | 30-panel braced bridges with two members out |
| 300 : 1 | 8 | 30-panel presets, intact ones among them |
| 1000 : 1 | 20 | presets of 20 to 30 panels, intact ones from 24 panels |

The test checks the 1000 : 1 row too: that wrong verdicts appear, so that this limit is not forgotten, and that they all go one way. The 150 : 1 and 300 : 1 rows were measured with the same cases. Every wrong verdict in the table is a sound truss taken for a mechanism. No mechanism was taken for a structure, so no collapse was missed; but an intact truss can fail `begin()` with `kConfigUnstable`, and a damaged one that still stands can be shown as a collapse. Keep the rigidities within 100 : 1.

The factorisation, in [Linalg.h](../src/itruss/core/Linalg.h):

```cpp
bool choleskyFactor(float* a, uint8_t n, float relTolerance, float* work, bool pivot = false,
                    uint8_t* labels = nullptr, uint16_t labelCount = 0);
inline bool choleskyFactorPivoted(float* a, uint8_t n, float relTolerance, float* work,
                                  uint8_t* labels, uint16_t labelCount);  // pivot = true
void choleskySolve(const float* l, uint8_t n, float* b);
```

`a` is the packed lower triangle, overwritten with L; `work` is n floats of scratch (the solver and the estimator each lend the vector they later solve for). A `false` return means singular or indefinite, and leaves `a` partly factored. Pivoting permutes rows and columns. Rather than hand back the permutation, the function renumbers the caller's own index table: every entry of `labels` that names a row of the matrix is changed to where that row now is, and entries of n or more are left alone. The solver passes its map from joint degrees of freedom to matrix rows, so nothing after the factorisation needs to know. After a pivoted factorisation `choleskySolve()` works in the permuted numbering. The estimator ([ForceEstimator.cpp](../src/itruss/core/ForceEstimator.cpp)) factorises its normal equations without pivoting.

## Design rules

The rules are listed in [CONTRIBUTING](../CONTRIBUTING.md#rules-the-code-follows). Here is why each exists.

### C++11

[Platform.h](../src/itruss/core/Platform.h) states the aim: the same sources build for an 8-bit ATmega328P, a dual-core ESP32, a desktop unit-test binary and WebAssembly. The library is held to C++11 in the test build ([tests/CMakeLists.txt](../tests/CMakeLists.txt), where both of its builds, with and without pivoting, compile with `-Werror` under a long list of warnings, with GCC and with Clang) and in the desktop half of the parity check (`-std=c++11`). The test harness itself is compiled as C++14 for convenience. The WebAssembly module is built as C++11 too ([build.sh](../simulator/wasm/build.sh)), so that the browser is not the only place where newer C++ would compile.

### No heap, no STL, no exceptions, no RTTI

An Uno has 2 KB of RAM. A heap fragments it, and an allocation that fails in an unattended installation has nobody to report to. All memory is static and sized at compile time (see [Sculpture<>](#static-storage-owned-by-sculpture)), so the "global variables" figure in the build output is the whole story: 1025 B for Minimal on an Uno, 4281 of 8192 B for PrattBridge on a Mega 2560.

There is no `String` and no `printf` either. [Text.h](../src/itruss/app/Text.h) explains: `printf` with float support costs roughly 3 KB of flash on an ATmega328P, and `String` fragments the heap. `TextWriter` and the `text::` functions format and parse numbers directly.

The WebAssembly build enforces part of this: [build.sh](../simulator/wasm/build.sh) compiles with `-fno-exceptions -fno-rtti -nostdlib++`, and [sim_api.cpp](../simulator/wasm/sim_api.cpp) has to supply only `__cxa_pure_virtual` to link.

### Nothing blocks

No `delay()`, no loop that waits for hardware, and every time-dependent function takes the current time as `uint32_t nowMs`. The original sketches showed what happens otherwise: their HX711 driver waited in `while (!is_ready());`, so one unplugged cell froze the whole sculpture, and the 2021 LCD code spent 500 ms per update in `delay()` ([Hx711Bank.h](../src/itruss/drivers/Hx711Bank.h), [StatusDisplay.h](../src/itruss/app/StatusDisplay.h), [Review](REVIEW.md)).

The only waits left in the library are microseconds long and inside the HX711 driver: each clock pulse is 1 microsecond wide inside a critical section, and `Hx711Bank::powerDown()` holds the clock high for 100 microseconds. Amplifiers on a shared clock are read together, so a group is read only when every amplifier in good standing has a conversion ready; nothing blocks meanwhile, and `poll()` tries again on the next pass. A group holds back for long only at start-up and after `powerUp()`, on purpose: until an amplifier has delivered its first conversion, its group waits for it up to the timeout (600 ms by default), because a chip that is still settling after power-up must not be called late. After that, an amplifier that is 250 ms late loses its standing, and the others on its clock carry on without it.

Outside the library three things can still hold the processor. Writing an addressable strip on an AVR keeps interrupts off for 30 microseconds per LED, 7 ms for the bridge's 230 LEDs; on a Mega, `NeoPixelSink` gives `millis()` the lost time back. A full serial transmit buffer makes `Stream::write()` wait inside the Arduino core. The console's telemetry stream does not wait for it: it asks the port how much room there is (`TextPort::writeRoom()`, which `StreamPort` answers from `Stream::availableForWrite()`) and sends a line a piece at a time, starting a new line only when the last one has gone. No piece, the opening one included, is longer than 18 bytes, and a piece is only started when the port has room for 20, so on a port that reports its room the stream never waits (test `console_telemetry_never_waits_for_a_slow_port`). Replies to commands, event lines and `watch` lines are written at once and can still wait, and so can the rest of a telemetry line that one of them interrupts, which is finished first so that every line stays one JSON object ([Serial console](SERIAL_CONSOLE.md#things-to-know-about-the-stream)). And the EEPROM or flash write behind `Settings::save()` and `erase()` takes as long as the board needs for it; that happens only when the record is saved or wiped.

Passing time in, instead of calling `millis()` inside the library, is also what makes the same code testable. The unit tests drive it with a simulated clock (`fakes::SimBoard::advanceMs()`), the parity check steps it in fixed 10 ms increments on the desktop and in simavr, and the browser simulator steps it from JavaScript (`sim_step()`). None of them needs a real clock, and every run is reproducible.

### Strings and tables in flash

Classic AVR is a Harvard machine: `const` data is copied into RAM at boot unless it is placed in program memory. [Platform.h](../src/itruss/core/Platform.h) provides the macros; on every other target they collapse to ordinary `const` data.

| Macro | On AVR | Elsewhere |
|---|---|---|
| `ITRUSS_FLASH` | `PROGMEM` | nothing |
| `ITRUSS_FLASH_U8(ptr)` | `pgm_read_byte(ptr)` | `*(const uint8_t*)(ptr)` |
| `ITRUSS_FLASH_U16(ptr)` | `pgm_read_word(ptr)` | `*(const uint16_t*)(ptr)` |
| `ITRUSS_FLASH_COPY(dst, src, size)` | `memcpy_P` | `memcpy` |
| `ITRUSS_STR(literal)` | `PSTR(literal)` | `(literal)` |

A string made with `ITRUSS_STR()` has the type `FlashString` and is read byte by byte with `ITRUSS_FLASH_U8()`, as `TextWriter::text()` and `text::matchWord()` do. Tables use `ITRUSS_FLASH`: the palettes (`kPalettes` in [LightEngine.cpp](../src/itruss/core/LightEngine.cpp), copied out with `ITRUSS_FLASH_COPY`), the buzzer patterns in [ToneSequencer.cpp](../src/itruss/drivers/ToneSequencer.cpp), the DFPlayer track lengths and the demo script.

```cpp
const uint8_t kPattern[] ITRUSS_FLASH = {55, 82, 68, 96, 74, 135};   // DemoPlayer.cpp
uint8_t percent = ITRUSS_FLASH_U8(&kPattern[step_ % kPatternLength]);
```

### 8-bit fixed point in the light engine

Every pixel of every frame goes through the light engine, 50 times a second. In software floating point on an ATmega that would cost tens of milliseconds per frame; in 8-bit fixed point it costs a few hundred microseconds ([Math8.h](../src/itruss/core/Math8.h)). The helpers are `scale8`, `qadd8`, `qsub8`, `lerp8`, `sin8`, `tri8`, `ease8`, `easeOut8`, `gamma8`, `sqrt8`, `unitToU8`, `hash8` and the xorshift generator `Rng`. `sqrt8()` is the inverse of `gamma8()`: the level to ask for so that an LED gives a given share of its full light. With gamma correction on, the light engine uses it where light moves from one LED to the next (the weld seam of a heal, the recoil after a snap), so that what one LED loses the next one gains and a member's total light stays steady.

Each expression is written with explicit widths, because `int` is 16 bits on AVR and 32 bits everywhere else and the results must match bit for bit. `hash8()` shows the trap: it multiplies as `unsigned` because a `uint16_t` promotes to a signed 32-bit `int` on ARM and ESP32, where `65535 * 40503` would overflow. The parity check prints CRCs of these functions on both kinds of processor (`sin8`, `tri8`, `ease8`, `easeOut8` and `gamma8` over all 256 inputs, the two-argument ones and `hash8()` over a grid of inputs) ([tests/README.md](../tests/README.md#avr-parity-check)); `sqrt8()` is checked against `gamma8()` by the host test `math8_square_root_undoes_gamma`.

The structural side (solver, estimator, `Structure`) uses `float`, where the precision matters and the work per tick is small.

### Interfaces with protected, non-virtual destructors

Every hardware boundary is an abstract class with pure virtual functions and a destructor that is `protected` and not `virtual`: `SensorArray`, `PixelSink`, `AudioSink`, `EventListener`, `Hal`, `ToneOutput`, `ByteSink`, `TextPort`, `Storage`, `CharDisplay`.

```cpp
class SensorArray {
 public:
  virtual uint8_t count() const = 0;
  // ...
 protected:
  ~SensorArray() {}
};
```

Objects are never created or destroyed through these interfaces: they are global objects in the sketch, handed to the library by pointer or reference. A protected destructor makes `delete` through the interface a compile error, and leaving it non-virtual keeps a deleting destructor, and with it `operator delete`, out of the vtables of a library that has no heap. One function has a default instead of being pure: `TextPort::writeRoom()` returns -1, "cannot tell", so a port that does not know its send buffer still works.

### Function-pointer hooks keep the solver out of direct mode

`Structure` has two modes. Model mode (`begin()`) needs `TrussSolver` and `ForceEstimator`; direct mode (`beginDirect()`, used by `DirectSculpture<>`) shows sensor *i* on member *i* and needs neither. Every model-mode call goes through three function pointers ([Structure.h](../src/itruss/core/Structure.h)):

| Hook | Points to | Does | Direct mode instead |
|---|---|---|---|
| `targetsHook_` | `Structure::modelTargets` | estimates the loads from the sensors (`ForceEstimator::estimateLoads`) unless loads are injected, then the member forces (`TrussSolver::memberForces`); zero in `kStateCollapsed` and `kStateFault`; returns the largest load | `computeTargets()` copies each valid sensor to its member |
| `resolveHook_` | `Structure::modelResolve` | re-solves the truss without the broken members; returns false if what is left is a mechanism, which is a collapse | collapse when `brokenCount() >= Behavior::directCollapseCount` (if that is not 0) |
| `refreshHook_` | `Structure::modelRefresh` | when a sensor starts or stops delivering, rebuilds the estimator from the intact truss without it; enters `kStateFault` (event `kEventFault`) if the remaining sensors cannot resolve the loads, and leaves it (`kEventFaultCleared`) when they can again: for `kStateActive` if members are broken and the rest still stands, `kStateCollapsed` if what is left is a mechanism, otherwise `kStateRest` | nothing; the member is marked `faulted` |

`begin()` sets the three pointers and `beginDirect()` sets them to `nullptr`. Because the three static functions are only reachable through addresses taken in `begin()`, a sketch that never calls `begin()` never references them, and the linker can leave the solver and the estimator out. On an Uno, ClassicTriangle (direct mode) takes 25940 B of flash (80 %) and TwoCellTriangle (model mode, with a solver and an estimator) 31434 B (97 %); the two sketches differ in other ways too, so the gap is not the solver alone.

### Static storage owned by `Sculpture<>`

`TrussModel`, `TrussSolver`, `ForceEstimator`, `Structure` and `LightEngine` own no memory. They work on arrays handed to them (`StructureStorage`, `SolverStorage`, `EstimatorStorage`, the `Segment` and flow-phase arrays). [`Sculpture<Joints, Members, Loads, Sensors, Displacements>`](../src/itruss/core/Sculpture.h) declares every one of those arrays as a member, sized from its template arguments, and wires them up in its constructor:

| Array | Size |
|---|---|
| packed Cholesky factor | *f* (*f* + 1) / 2 floats, *f* = 2 × Joints − 3 |
| solver vector and degree-of-freedom map | 2 × Joints floats and 2 × Joints bytes; the vector is also the factorisation's scratch space |
| member influence matrix | Members × Loads floats |
| joint influence (only with `Displacements = true`) | 2 × Joints × Loads floats |
| estimator gain | Loads × Sensors floats |
| estimator work space | Loads × (Loads + 1) / 2 + Loads floats |
| member states, targets, segments, flow phases | one each per member |

The template arguments are upper bounds. Adding more joints, members or load points than they allow fails (`kNone`, or `false` from a preset) and marks the model as overflowed, so `begin()` returns `kConfigNoMemory` rather than solve a truss with pieces missing; so does a solver or estimator without enough workspace. Nothing writes past an array. `DirectSculpture<Members>` is `Sculpture<2, Members, 1, Members, false>`, which keeps the solver arrays at their minimum.

## Extending it

Each recipe names the interface and its exact pure virtual functions. Implementations go in your sketch; nothing in the library has to change unless you want to contribute them. The library's own classes are written without `override`; adding it, as the test fakes do, is fine.

### A new board profile

Pins are not part of the library; they are defaults for the examples. For one sketch, define the pins before the include, and let `ITRUSS_REQUIRE_HX_PINS` check the list against the number of cells:

```cpp
#define ITRUSS_PIN_PIXELS 5
#define ITRUSS_PIN_HX_CLOCK 2
#define ITRUSS_PIN_HX_DATA {3, 4, 6, 7, 8, 9}
#include <InteractiveTruss.h>

const uint8_t kCells = 4;
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
ITRUSS_REQUIRE_HX_PINS(kHxData, kCells);
```

To add a board family for everyone, add a branch to [BoardProfile.h](../src/itruss/boards/BoardProfile.h), before the generic `#else`, that defines the family's defaults. The names a sketch reads (`ITRUSS_PIN_*`, `ITRUSS_LOGIC_3V3`, `ITRUSS_BOARD_BIG`) are derived from these at the end of the file.

| Macro | Meaning |
|---|---|
| `ITRUSS_BOARD_NAME` | display name |
| `ITRUSS_DEFAULT_PIXELS`, `ITRUSS_DEFAULT_BUZZER`, `ITRUSS_DEFAULT_BUTTON` | pins |
| `ITRUSS_DEFAULT_HX_CLOCK` | shared HX711 clock pin |
| `ITRUSS_DEFAULT_HX_DATA` | the pins that can take an amplifier's data line, `{a, b, c, ...}`: up to six |
| `ITRUSS_DEFAULT_HX_MAX` | how many entries that list has (6 on most boards, 5 on the ESP32-C3, 3 on the ESP8266) |
| `ITRUSS_DEFAULT_DF_TX`, `ITRUSS_DEFAULT_DF_RX` | optional: serial pins for a DFPlayer, where `Serial1` has no usable default (the ESP32 family). They become `ITRUSS_PIN_DF_TX` and `ITRUSS_PIN_DF_RX` |
| `ITRUSS_DEFAULT_3V3` | 1 on 3.3 V boards |
| `ITRUSS_DEFAULT_BIG` | 1 if the board has room for the console and the 23-member bridge |

A board with the Uno's pin names needs only an entry in the list inside the generic branch, for its name, `ITRUSS_DEFAULT_3V3` and `ITRUSS_DEFAULT_BIG`; the nRF52 and mbed boards have theirs there. Avoid the pins the header comment lists: serial 0 and 1; flash, PSRAM, boot-strapping and input-only pins; and the default I2C pins, which the defaults leave free on the Uno, Nano, Mega and Pico but not on the Leonardo, Micro or ESP8266. A data pin needs an internal pull-up, which makes an unplugged amplifier read as "never ready"; a pin without one, such as GPIO16 on the ESP8266, can take the clock. If the core ships an EEPROM library, add its architecture macro to the `ITRUSS_HAS_EEPROM` test in [Peripherals.h](../src/itruss/arduino/Peripherals.h), and to the `EEPROM.begin()` / `EEPROM.commit()` branches of `BoardStorage` if it emulates EEPROM in flash; a core whose `EEPROM.write()` erases flash for every byte needs buffered calls, as the STM32 branch has. Then add the board to the `compile` matrix in [ci.yml](../.github/workflows/ci.yml) and to [Boards](BOARDS.md).

### A new pixel sink: `PixelSink`

For LEDs that are not driven through an Adafruit_NeoPixel-compatible class or discrete pins ([LightEngine.h](../src/itruss/core/LightEngine.h)):

```cpp
virtual uint16_t pixelCount() const = 0;
virtual void setPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b) = 0;
virtual void clear() = 0;                  // set every pixel to black
virtual void scaleAll(uint8_t scale) = 0;  // multiply every pixel by scale / 256
virtual void show() = 0;                   // push the frame to the LEDs
```

Each frame, `LightEngine::update()` calls `clear()`, then `setPixel()` for what it draws, then `scaleAll()` if the frame is over `LightConfig::maxMilliamps`, then `show()`. A sink that keeps its own buffer:

```cpp
template <uint16_t Count>
class BufferedPixels : public itruss::PixelSink {
 public:
  uint16_t pixelCount() const { return Count; }
  void setPixel(uint16_t i, uint8_t r, uint8_t g, uint8_t b) {
    if (i >= Count) return;
    rgb_[i * 3u] = r;
    rgb_[i * 3u + 1u] = g;
    rgb_[i * 3u + 2u] = b;
  }
  void clear() { memset(rgb_, 0, sizeof(rgb_)); }
  void scaleAll(uint8_t scale) {
    for (uint16_t i = 0; i < Count * 3u; ++i) rgb_[i] = (uint8_t)(((uint16_t)rgb_[i] * scale) >> 8);
  }
  void show() {
    // hand rgb_ to the LED driver here; return quickly
  }

 private:
  uint8_t rgb_[Count * 3];
};
```

Attach it with `sculpture.attachPixels(&sink)` and map members to pixels with `lights().mapEvenly()` or `mapMember()`. Reference implementations: `NeoPixelSink` and `DiscreteLedSink` in [Pixels.h](../src/itruss/arduino/Pixels.h), `fakes::PixelBuffer` in [fakes.h](../tests/fakes.h).

### A new audio sink: `AudioSink`

`SoundEngine` decides when a sound plays; the sink decides how ([SoundEngine.h](../src/itruss/core/SoundEngine.h)):

```cpp
virtual void play(uint8_t sound, uint8_t intensity, uint8_t place) = 0;  // SoundId, 0..255, 0..255
virtual void update(uint32_t nowMs) = 0;                                 // called every tick
```

`sound` is a `SoundId` (`kSoundBoot` = 1 to `kSoundTare` = 11; the numbers are also the track numbers of the sample pack), `intensity` how loud, `place` where along the sculpture (for panning). `play()` must return at once; sequence anything longer from `update()`, which `SoundEngine::update()` calls every tick. For example, a sink that forwards each sound to another device over a serial line:

```cpp
class SerialCue : public itruss::AudioSink {
 public:
  explicit SerialCue(Stream& out) : out_(out) {}
  void play(uint8_t sound, uint8_t intensity, uint8_t place) {
    const uint8_t frame[4] = {0xA5, sound, intensity, place};
    out_.write(frame, sizeof(frame));
  }
  void update(uint32_t) {}

 private:
  Stream& out_;
};
```

Attach with `sculpture.attachAudio(&sink)`. Reference implementations: `ToneSequencer` (a pattern player over `ToneOutput`, wrapped as `Buzzer<Pin>` and `BuzzerAudio`) and `DfPlayer` (10-byte frames over `ByteSink`, one sound at a time by priority). See [Sound](SOUND.md).

### A new sensor front end: `SensorArray` and `Hal`

There are two levels to plug in at.

**A different HX711 platform.** If the amplifiers are HX711s but the board is not an Arduino, implement `Hal` ([Hal.h](../src/itruss/drivers/Hal.h)) and keep `LoadCellArray` unchanged:

```cpp
virtual void pinOutput(uint8_t pin) = 0;
virtual void pinInput(uint8_t pin, bool pullUp) = 0;
virtual void pinWrite(uint8_t pin, bool high) = 0;
virtual bool pinRead(uint8_t pin) = 0;
virtual void delayMicros(uint16_t microseconds) = 0;
virtual void enterCritical() = 0;  // interrupts off; kept to a few microseconds
virtual void exitCritical() = 0;
```

`ArduinoHal` is seven one-line functions over `pinMode`, `digitalWrite`, `digitalRead`, `delayMicroseconds`, `noInterrupts` and `interrupts`; on the ESP32 the critical section is a FreeRTOS one instead (`portENTER_CRITICAL`, `portEXIT_CRITICAL`), because `noInterrupts()` did nothing there before version 2 of the core and the HX711 goes to sleep if its clock stays high for 60 microseconds. `fakes::SimBoard` implements the same interface against a model of the chip.

**A different kind of sensor.** For another ADC or another kind of force sensor, implement `SensorArray` ([SensorArray.h](../src/itruss/core/SensorArray.h)):

```cpp
virtual uint8_t count() const = 0;
virtual void poll(uint32_t nowMs) = 0;                     // service the hardware; must return quickly
virtual bool read(uint8_t index, float& force) const = 0;  // false if not delivering data
virtual bool overloaded() const = 0;                       // any sensor near its physical rating
```

`read()` returns a calibrated force, positive in tension, in the same unit as the capacities. Returning false marks the sensor as faulted: in model mode the estimator is rebuilt without it, in direct mode its member shows the fault. `overloaded()` drives the hardware-protection alarm. The easiest way to get filtering, tare, calibration and fault detection is to keep a `LoadCell` per channel and feed it raw counts with `addSample(raw, nowMs)`, or `markMissing()` when the ADC falls silent. The tare rules come with it: `markMissing()` abandons a tare in progress, so readings from before and after a fault are never averaged together, and a tare asked for while the cell is out is not kept for later (only a cell never tared since power-up gets its first tare when it comes back). That is what the browser simulator's `Cells` class does in [sim_api.cpp](../simulator/wasm/sim_api.cpp):

```cpp
class MyAdcCells : public itruss::SensorArray {
 public:
  uint8_t count() const { return 2; }
  void poll(uint32_t nowMs) {
    for (uint8_t i = 0; i < 2; ++i) {
      int32_t raw;
      if (myAdcResultReady(i, raw)) cell[i].addSample(raw, nowMs);  // your ADC driver
    }
  }
  bool read(uint8_t i, float& force) const {
    if (i >= 2) return false;
    force = cell[i].force();
    return cell[i].valid();
  }
  bool overloaded() const { return cell[0].overloaded() || cell[1].overloaded(); }

  itruss::LoadCell cell[2];
};
```

`myAdcResultReady()` stands for your own non-blocking driver. Attach with `sculpture.attachSensors(&cells)`; the structure still needs `addMemberSensor()` or `addLoadSensor()` for each channel, in the same order. The console's `tare`, `cal` and `scale` commands and `Settings` work only with a `LoadCellArrayBase`.

### A new truss preset

A preset is a function that fills a `TrussModel` ([Presets.cpp](../src/itruss/core/Presets.cpp)). It can live in a sketch; it only needs to go into `itruss::presets` if others should have it. The pattern every preset follows: clear the model, check the arguments, check the sizes (and mark the model as overflowed if they are too small, so that `begin()` reports `kConfigNoMemory` rather than `kConfigEmpty`), add joints, members (in the order the LED strip is laid), supports and load points, and report success.

```cpp
// A square with one diagonal: 4 joints, 5 members, 1 load point.
bool squareFrame(itruss::TrussModel& model, float side) {
  model.clear();
  if (!(side > 0.0f)) return false;
  if (model.maxJoints() < 4 || model.maxMembers() < 5 || model.maxLoads() < 1) {
    model.markOverflowed();  // begin() will say "sizes too small", not "no members"
    return false;
  }
  const uint8_t a = model.addJoint(0.0f, 0.0f);
  const uint8_t b = model.addJoint(side, 0.0f);
  const uint8_t c = model.addJoint(side, side);
  const uint8_t d = model.addJoint(0.0f, side);
  model.addMember(a, b);  // 0 bottom
  model.addMember(b, c);  // 1 right
  model.addMember(c, d);  // 2 top
  model.addMember(d, a);  // 3 left
  model.addMember(a, c);  // 4 diagonal
  model.pin(a);
  model.roller(b);
  model.addVerticalLoad(c);
  return model.memberCount() == 5;
}
```

Use it with a `Sculpture<4, 5, 1, 1>` (or more sensors) and `sculpture.begin()`; a non-zero `ConfigError` means the shape is a mechanism (`kConfigUnstable`), the sensors cannot see the loads (`kConfigUnobservable`), a sensor names a member or load point that does not exist (`kConfigBadSensor`) or the template sizes are too small (`kConfigNoMemory`). Every piece has to fit: a joint, member or load point that the storage refused marks the model as overflowed, and `begin()` then returns `kConfigNoMemory`. A preset that can do without a piece checks for room first, as `triangle()` does before it adds its sideways load point (`if (model.maxLoads() >= 2)`), so that a `Sculpture<3, 3, 1, ...>` gets a working triangle with one load point. `TrussModel::indeterminacy()` tells you whether one snap will bring it down (0) or the load can find another way (above 0). A preset added to the library also gets a check in `presets_have_the_documented_size_and_are_determinate` and `solver_every_preset_is_in_equilibrium` ([test_truss.cpp](../tests/test_truss.cpp)) and a drawing in [Presets.h](../src/itruss/core/Presets.h); [Theory](THEORY.md) covers the statics.

### A new storage back end: `Storage`

`Settings` keeps its record in anything that stores bytes ([Settings.h](../src/itruss/app/Settings.h)):

```cpp
virtual uint8_t readByte(uint16_t address) = 0;
virtual void writeByte(uint16_t address, uint8_t value) = 0;
virtual bool commit() = 0;  // flush where writes are buffered; false if the medium refused
```

In `save()`, `Settings` first reads the stored record, so that the parts the sketch does not own are kept. It then reads each byte before writing it and only writes bytes that changed, calls `commit()` once, and reads the whole record back: `save()` returns `true` only if `commit()` returned `true` and what the medium gives back is intact. The read-back catches a medium that swallows writes and still claims success (test `settings_report_a_medium_that_does_not_keep_them`). It cannot catch a write that never left RAM: on a back end that keeps the bytes in a buffer until `commit()`, as the cores that emulate EEPROM in flash do, the buffer reads back intact even when the flash refused it. Such a back end must return the medium's real answer from `commit()`, or, as `BoardStorage` does on STM32, fill its buffer again from the medium after the flush so that the read-back sees what was kept. A back end that writes straight to the medium returns `true`. `erase()` writes one byte and calls `commit()`. A back end over a page-buffered medium therefore only needs to write the page in `commit()` and say whether that worked:

```cpp
class PagedStorage : public itruss::Storage {
 public:
  uint8_t readByte(uint16_t address) { return page_[address % sizeof(page_)]; }
  void writeByte(uint16_t address, uint8_t value) {
    page_[address % sizeof(page_)] = value;
    dirty_ = true;
  }
  bool commit() {
    if (!dirty_) return true;
    // write page_ to the medium here, and return false if it refuses
    dirty_ = false;
    return true;
  }

 private:
  uint8_t page_[64];
  bool dirty_ = false;
};
```

Here `readByte()` answers from `page_`, so the read-back always sees what was written: `commit()` is the only place that can report a lost write.

`Settings::size(cellCount)` tells you how many bytes the record needs from its `baseAddress`, at most `Settings::size(Settings::kMaxCells)`: 254 bytes for 30 cells. A blank medium should read back as anything but a valid record (erased flash reads 0xFF, which fails the magic check). There is one copy of the record, so a reset in the middle of a save can leave it damaged; it is then ignored, and the sketch starts with its defaults. Reference implementations: `BoardStorage` in [Peripherals.h](../src/itruss/arduino/Peripherals.h) (`commit()` returns `EEPROM.commit()`'s answer on ESP32, ESP8266 and RP2040, and uses buffered writes on the STM32 core, where every `EEPROM.write()` would erase a flash sector), `fakes::MemoryStorage` in [fakes.h](../tests/fakes.h), whose `failCommit` plays a flash that refuses the write (test `settings_believe_the_medium_not_the_intention`).

### A new display: `CharDisplay`

`StatusDisplay` draws two rows of 16 or 20 characters on anything that can position a cursor and write a character ([StatusDisplay.h](../src/itruss/app/StatusDisplay.h)):

```cpp
virtual void setCursor(uint8_t column, uint8_t row) = 0;
virtual void writeChar(char c) = 0;
```

Any LCD class with `setCursor(column, row)` and `write(byte)` (LiquidCrystal, LiquidCrystal_I2C, hd44780) already works through `LcdDisplay<Lcd>` in [Peripherals.h](../src/itruss/arduino/Peripherals.h). For anything else:

```cpp
class MyDisplay : public itruss::CharDisplay {
 public:
  void setCursor(uint8_t column, uint8_t row) { col_ = column; row_ = row; }
  void writeChar(char c) {
    if (row_ < 2 && col_ < 20) text_[row_][col_] = c;
    ++col_;
    // or send (row_, col_, c) to the device
  }
  char text_[2][20];

 private:
  uint8_t col_ = 0;
  uint8_t row_ = 0;
};

MyDisplay display;
itruss::StatusDisplay statusDisplay(display, 16);
// loop(): statusDisplay.update(sculpture.structure(), now);
```

`StatusDisplay` only rewrites characters that changed and refreshes at most every 200 ms (`setRefreshMs()`), so a slow display does not hold up the lights.

## The simulator

The browser simulator does not reimplement the firmware; it runs it. [sim_api.cpp](../simulator/wasm/sim_api.cpp) is compiled with the library's own sources into `itruss_sim.wasm` by [build.sh](../simulator/wasm/build.sh): everything in `src/itruss/core/`, plus `LoadCell.cpp`, `StatusDisplay.cpp` and `Text.cpp`. It supplies what a board has and a browser lacks, through the same interfaces a sketch would use:

| Interface | In the simulator |
|---|---|
| `SensorArray` | `Cells`: works out what each load cell would read for the loads the page applies, adds noise, samples at the HX711's rate and feeds the library's `LoadCell` filters |
| `PixelSink` | `Strip`: a plain RGB buffer the page reads back |
| `AudioSink` | `Speaker`: a log of the sounds requested |
| `CharDisplay` | `Lcd`: a 2 × 20 character buffer, drawn by `StatusDisplay` with 16 columns |
| `EventListener` | `EventLogger`: the events since the last read |

The sculpture is a `Sculpture<24, 48, 12, 12, true>`, the last argument keeping joint displacements for drawing. Plain C functions with the `sim_` prefix (`sim_init`, `sim_step`, `sim_set_load`, `sim_pixels` and so on) form the page's interface. The drivers that talk to real chips (`Hx711Bank`, `LoadCellArray`, `ToneSequencer`, `DfPlayer`), the console and the settings are not part of the module. The module is built as C++11, like the boards, and is 45808 bytes. See [Simulator](SIMULATOR.md).

## How it is tested

The core, drivers and app layers are tested on the desktop with 166 test cases (`itruss_tests`, 7137 checks), against hand calculations and against a behavioural model of the HX711. The truss tests run a second time (`itruss_tests_small`, 27 test cases, 207 checks) with the solver built as on the 2 KB boards, without pivoting. Both run under `ctest`. In local builds both pass with GCC 13, under AddressSanitizer and UndefinedBehaviorSanitizer, and with Clang 18, without them; the CI job builds with both compilers and the sanitizers, but has not run yet. The same work-out is run on a simulated ATmega2560 and compared line by line with the desktop build, and the WebAssembly module has its own smoke test. What each test covers, how to run them and what CI does is in [tests/README.md](../tests/README.md).

Version 3 has not yet been run on a physical sculpture. The arduino layer is the part the host tests cannot reach. The examples are built locally for the AVR boards with avr-gcc, and the two places where the glue reaches into an AVR's timers are measured in the simavr simulator by [extras/avr-timers](../extras/avr-timers): on a simulated Uno and Mega, `TimerCheck` plays tones on Timer 1's pin with interrupts off throughout and counts the edges, checks that Timer 1 is given back as it was, and on the Mega times `millis()` against a reference timer while a 230-LED strip is written 50 times. The builds for the other board families exist only as CI jobs that have not run yet. [First power-up](BRINGUP.md) is the procedure for checking it all on real hardware.
