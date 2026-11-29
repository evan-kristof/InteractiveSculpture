# Architecture

How the source is organised, what one pass of `loop()` does, the rules the code follows and why, and where to plug in new hardware. Read it before changing anything under [`src/`](../src); for the public API see [API](API.md), for the maths [Theory](THEORY.md).

## Contents

- [Layers](#layers)
- [One `update()`](#one-update)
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
    arduino/    thin glue to the Arduino API (pins, tone(), Stream, EEPROM, LCD, NeoPixel)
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

**arduino** implements those interfaces with the Arduino API, and nothing else: `ArduinoHal`, `TonePin` and `BuzzerAudio`, `StreamPort` (a `TextPort` and a `ByteSink` over any `Stream`), `PushButton`, `NeoPixelSink<Strip>`, `DiscreteLedSink` and `DiscreteLeds<Count>`, `LcdDisplay<Lcd>`, `BoardStorage`. These headers compile only when `ARDUINO` is defined; [`InteractiveTruss.h`](../src/InteractiveTruss.h) includes them, and `BoardProfile.h`, only then.

**boards** maps each board family to default pins (`ITRUSS_PIN_PIXELS`, `ITRUSS_PIN_BUZZER`, `ITRUSS_PIN_BUTTON`, `ITRUSS_PIN_HX_CLOCK`, `ITRUSS_PIN_HX_DATA`) and two flags, `ITRUSS_LOGIC_3V3` and `ITRUSS_BOARD_BIG`. The library never reads these; only the examples do. See [Boards](BOARDS.md).

The dependency only runs one way. Nothing in core includes drivers, app or arduino, which is why everything except `arduino/` and `boards/` builds on a desktop and in the unit tests, and why the core can be built as WebAssembly.

## One `update()`

A sketch's `loop()` calls `sculpture.update(millis())` and, if it has them, `console.update(now)` and `statusDisplay.update(sculpture.structure(), now)`. This is what happens inside, in order ([Sculpture.h](../src/itruss/core/Sculpture.h), [Structure.cpp](../src/itruss/core/Structure.cpp)):

```mermaid
flowchart TD
    start["loop(): now = millis()"] --> poll

    subgraph sensors["every call: sensors"]
        poll["SensorArray::poll(now)<br/>LoadCellArrayBase: Hx711Bank::poll reads every amplifier with a conversion waiting"]
        poll --> cell["LoadCell::addSample(raw, now)<br/>median of three, smoothing, tare, zero tracking, fault and overload checks"]
        cell --> set["unless loads are injected:<br/>Structure::setSensor(i, force, valid)<br/>Structure::setAlarm(overloaded())"]
    end

    set --> tick{"tickMs (10 ms)<br/>since last tick?"}

    subgraph structure["every tick: Structure::update(now)"]
        refresh["a sensor changed validity:<br/>refreshHook_ rebuilds the estimator,<br/>enters or leaves kStateFault"]
        refresh --> targets["computeTargets()<br/>model mode, targetsHook_: ForceEstimator::estimateLoads,<br/>then TrussSolver::memberForces<br/>direct mode: member i = sensor i"]
        targets --> step["stepMember() for each member<br/>smoothing (smoothingMs), utilization = abs(force) / capacity,<br/>phase ok / warning / critical, snap after snapDwellMs<br/>or at once above instantSnapRatio"]
        step --> resolve["after a snap: resolveHook_ re-solves without the broken members;<br/>no solution = mechanism = kStateCollapsed<br/>direct mode: collapse after directCollapseCount snaps"]
        resolve --> fsm["state machine<br/>rest, active, collapsed, healing, fault;<br/>auto-heal after healDelayMs of quiet"]
    end

    tick -- yes --> refresh
    fsm --> sound["SoundEngine::update(structure, now)<br/>creaks; AudioSink::update(now)"]
    tick -- no --> lights
    sound --> lights["every call: LightEngine::update(structure, now)<br/>renders a frame if frameMs (20 ms) has passed:<br/>clear, draw, power limit (scaleAll), show"]

    fsm -. "events: touch, warning, snap, collapse, heal ..." .-> listeners["EventListener::onEvent()<br/>LightEngine, SoundEngine, Console<br/>(up to 4 listeners)"]

    lights --> console["sketch: Console::update(now)<br/>reads up to 32 bytes, runs a finished line,<br/>prints telemetry and watch lines when due"]
    console --> lcd["sketch: StatusDisplay::update(structure, now)<br/>redraws changed characters, every 200 ms at most"]
```

Points worth knowing:

- **Events are synchronous.** `Structure::emit()` calls every registered `EventListener::onEvent()` before returning. `Sculpture<>` registers its `LightEngine` and `SoundEngine` in its constructor; `Console::begin()` registers the console. `Structure::addListener()` accepts four.
- **Three rates.** Sensors are polled on every call, the structure is recomputed every `tickMs` (default 10 ms, `Sculpture::setTickMs()`), and a light frame is drawn every `LightConfig::frameMs` (default 20 ms). The structure's time step is capped at 250 ms, so a stalled loop does not produce one huge jump.
- **Injection replaces the sensors.** When `Structure::injectLoads()` or `injectMemberForces()` has been called (`DemoPlayer`, the tests, the parity check), `Sculpture::update()` still polls the sensors but does not pass their readings on.
- **Time is wrap-safe.** All intervals are computed as `(uint32_t)(nowMs - since)`, so the `millis()` rollover after about 49.7 days is harmless (test `structure_survives_the_millis_rollover`).

## Design rules

The rules are listed in [CONTRIBUTING](../CONTRIBUTING.md#rules-the-code-follows). Here is why each exists.

### C++11

[Platform.h](../src/itruss/core/Platform.h) states the aim: the same sources build for an 8-bit ATmega328P, a dual-core ESP32, a desktop unit-test binary and WebAssembly. The library is held to C++11 in the test build ([tests/CMakeLists.txt](../tests/CMakeLists.txt), where it also builds with `-Werror` under a long list of warnings) and in the desktop half of the parity check (`-std=c++11`). The test harness itself is compiled as C++14 for convenience, and the WebAssembly module as C++17.

### No heap, no STL, no exceptions, no RTTI

An Uno has 2 KB of RAM. A heap fragments it, and an allocation that fails in an unattended installation has nobody to report to. All memory is static and sized at compile time (see [Sculpture<>](#static-storage-owned-by-sculpture)), so the "global variables" figure in the build output is the whole story: 979 B for Minimal on an Uno, 4210 of 8192 B for PrattBridge on a Mega 2560.

There is no `String` and no `printf` either. [Text.h](../src/itruss/app/Text.h) explains: `printf` with float support costs roughly 3 KB of flash on an ATmega328P, and `String` fragments the heap. `TextWriter` and the `text::` functions format and parse numbers directly.

The WebAssembly build enforces part of this: [build.sh](../simulator/wasm/build.sh) compiles with `-fno-exceptions -fno-rtti -nostdlib++`, and [sim_api.cpp](../simulator/wasm/sim_api.cpp) has to supply only `__cxa_pure_virtual` to link.

### Nothing blocks

No `delay()`, no loop that waits for hardware, and every time-dependent function takes the current time as `uint32_t nowMs`. The original sketches showed what happens otherwise: their HX711 driver waited in `while (!is_ready());`, so one unplugged cell froze the whole sculpture, and the 2021 LCD code spent 500 ms per update in `delay()` ([Hx711Bank.h](../src/itruss/drivers/Hx711Bank.h), [StatusDisplay.h](../src/itruss/app/StatusDisplay.h), [Review](REVIEW.md)).

The only waits left are microseconds long and inside the HX711 driver: each clock pulse is 1 microsecond wide inside a critical section, and `Hx711Bank::powerDown()` holds the clock high for 100 microseconds. Outside the library, a full serial transmit buffer can still make `Stream::write()` wait inside the Arduino core, which is why the telemetry period should leave room for each line ([Serial console](SERIAL_CONSOLE.md#things-to-know-about-the-stream)).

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

Every pixel of every frame goes through the light engine, 50 times a second. In software floating point on an ATmega that would cost tens of milliseconds per frame; in 8-bit fixed point it costs a few hundred microseconds ([Math8.h](../src/itruss/core/Math8.h)). The helpers are `scale8`, `qadd8`, `qsub8`, `lerp8`, `sin8`, `tri8`, `ease8`, `easeOut8`, `gamma8`, `unitToU8`, `hash8` and the xorshift generator `Rng`.

Each expression is written with explicit widths, because `int` is 16 bits on AVR and 32 bits everywhere else and the results must match bit for bit. `hash8()` shows the trap: it multiplies as `unsigned` because a `uint16_t` promotes to a signed 32-bit `int` on ARM and ESP32, where `65535 * 40503` would overflow. The parity check prints CRCs of these functions on both kinds of processor (the one-argument curves over all 256 inputs, the two-argument ones and `hash8()` over a grid of inputs) ([tests/README.md](../tests/README.md#avr-parity-check)).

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

Objects are never created or destroyed through these interfaces: they are global objects in the sketch, handed to the library by pointer or reference. A protected destructor makes `delete` through the interface a compile error, and leaving it non-virtual keeps a deleting destructor, and with it `operator delete`, out of the vtables of a library that has no heap.

### Function-pointer hooks keep the solver out of direct mode

`Structure` has two modes. Model mode (`begin()`) needs `TrussSolver` and `ForceEstimator`; direct mode (`beginDirect()`, used by `DirectSculpture<>`) shows sensor *i* on member *i* and needs neither. Every model-mode call goes through three function pointers ([Structure.h](../src/itruss/core/Structure.h)):

| Hook | Points to | Does | Direct mode instead |
|---|---|---|---|
| `targetsHook_` | `Structure::modelTargets` | estimates the loads from the sensors (`ForceEstimator::estimateLoads`) unless loads are injected, then the member forces (`TrussSolver::memberForces`); zero in `kStateCollapsed` and `kStateFault`; returns the largest load | `computeTargets()` copies each valid sensor to its member |
| `resolveHook_` | `Structure::modelResolve` | re-solves the truss without the broken members; returns false if what is left is a mechanism, which is a collapse | collapse when `brokenCount() >= Behavior::directCollapseCount` (if that is not 0) |
| `refreshHook_` | `Structure::modelRefresh` | when a sensor starts or stops delivering, rebuilds the estimator from the intact truss without it; enters `kStateFault` (event `kEventFault`) if the remaining sensors cannot resolve the loads, and leaves it (`kEventFaultCleared`) when they can again | nothing; the member is marked `faulted` |

`begin()` sets the three pointers and `beginDirect()` sets them to `nullptr`. Because the three static functions are only reachable through addresses taken in `begin()`, a sketch that never calls `begin()` never references them, and the linker can leave the solver and the estimator out. On an Uno, ClassicTriangle (direct mode) takes 24654 B of flash (76 %) and TwoCellTriangle (model mode, with a solver and an estimator) 29800 B (92 %); the two sketches differ in other ways too, so the gap is not the solver alone.

### Static storage owned by `Sculpture<>`

`TrussModel`, `TrussSolver`, `ForceEstimator`, `Structure` and `LightEngine` own no memory. They work on arrays handed to them (`StructureStorage`, `SolverStorage`, `EstimatorStorage`, the `Segment` and flow-phase arrays). [`Sculpture<Joints, Members, Loads, Sensors, Displacements>`](../src/itruss/core/Sculpture.h) declares every one of those arrays as a member, sized from its template arguments, and wires them up in its constructor:

| Array | Size |
|---|---|
| packed Cholesky factor | *f* (*f* + 1) / 2 floats, *f* = 2 × Joints − 3 |
| member influence matrix | Members × Loads floats |
| joint influence (only with `Displacements = true`) | 2 × Joints × Loads floats |
| estimator gain | Loads × Sensors floats |
| estimator work space | Loads × (Loads + 1) / 2 + Loads floats |
| member states, targets, segments, flow phases | one each per member |

The template arguments are upper bounds. Adding more joints, members or load points than they allow fails (`kNone`, or `false` from a preset), and a solver or estimator without enough workspace makes `begin()` return `kConfigNoMemory`; nothing writes past an array. `DirectSculpture<Members>` is `Sculpture<2, Members, 1, Members, false>`, which keeps the solver arrays at their minimum.

## Extending it

Each recipe names the interface and its exact pure virtual functions. Implementations go in your sketch; nothing in the library has to change unless you want to contribute them. The library's own classes are written without `override`; adding it, as the test fakes do, is fine.

### A new board profile

Pins are not part of the library; they are defaults for the examples. For one sketch, define the pins before the include:

```cpp
#define ITRUSS_PIN_PIXELS 5
#define ITRUSS_PIN_HX_CLOCK 2
#define ITRUSS_PIN_HX_DATA {3, 4, 6, 7, 8, 9}
#include <InteractiveTruss.h>
```

To add a board family for everyone, add a branch to [BoardProfile.h](../src/itruss/boards/BoardProfile.h), before the generic `#else`, that defines:

| Macro | Meaning |
|---|---|
| `ITRUSS_BOARD_NAME` | display name |
| `ITRUSS_DEFAULT_PIXELS`, `ITRUSS_DEFAULT_BUZZER`, `ITRUSS_DEFAULT_BUTTON` | pins |
| `ITRUSS_DEFAULT_HX_CLOCK` | shared HX711 clock pin |
| `ITRUSS_DEFAULT_HX_DATA` | six data pins, `{a, b, c, d, e, f}` |
| `ITRUSS_DEFAULT_HX_MAX` | optional: how many of those six are usable (default 6; 3 on ESP8266) |
| `ITRUSS_LOGIC_3V3` | 1 on 3.3 V boards |
| `ITRUSS_BOARD_BIG` | 1 if the board has room for the console and the 23-member bridge |

Avoid the pins the header comment lists (serial 0/1, boot-strapping and input-only pins, the default I2C pins). If the core ships an EEPROM library, add its architecture macro to the `ITRUSS_HAS_EEPROM` test in [Peripherals.h](../src/itruss/arduino/Peripherals.h), and to the `EEPROM.begin()` / `EEPROM.commit()` branches of `BoardStorage` if it emulates EEPROM in flash. Then add the board to the `compile` matrix in [ci.yml](../.github/workflows/ci.yml) and to [Boards](BOARDS.md).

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

Attach with `sculpture.attachAudio(&sink)`. Reference implementations: `ToneSequencer` (a pattern player over `ToneOutput`, wrapped as `BuzzerAudio`) and `DfPlayer` (10-byte frames over `ByteSink`). See [Sound](SOUND.md).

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

`ArduinoHal` is seven one-line functions over `pinMode`, `digitalWrite`, `digitalRead`, `delayMicroseconds`, `noInterrupts` and `interrupts`. `fakes::SimBoard` implements the same interface against a model of the chip.

**A different kind of sensor.** For another ADC or another kind of force sensor, implement `SensorArray` ([SensorArray.h](../src/itruss/core/SensorArray.h)):

```cpp
virtual uint8_t count() const = 0;
virtual void poll(uint32_t nowMs) = 0;                     // service the hardware; must return quickly
virtual bool read(uint8_t index, float& force) const = 0;  // false if not delivering data
virtual bool overloaded() const = 0;                       // any sensor near its physical rating
```

`read()` returns a calibrated force, positive in tension, in the same unit as the capacities. Returning false marks the sensor as faulted: in model mode the estimator is rebuilt without it, in direct mode its member shows the fault. `overloaded()` drives the hardware-protection alarm. The easiest way to get filtering, tare, calibration and fault detection is to keep a `LoadCell` per channel and feed it raw counts with `addSample(raw, nowMs)`, or `markMissing()` when the ADC falls silent. That is what the browser simulator's `Cells` class does in [sim_api.cpp](../simulator/wasm/sim_api.cpp):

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

A preset is a function that fills a `TrussModel` ([Presets.cpp](../src/itruss/core/Presets.cpp)). It can live in a sketch; it only needs to go into `itruss::presets` if others should have it. The pattern every preset follows: clear the model, check the sizes, add joints, members (in the order the LED strip is laid), supports and load points, and report success.

```cpp
// A square with one diagonal: 4 joints, 5 members, 1 load point.
bool squareFrame(itruss::TrussModel& model, float side) {
  model.clear();
  if (!(side > 0.0f)) return false;
  if (model.maxJoints() < 4 || model.maxMembers() < 5 || model.maxLoads() < 1) return false;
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

Use it with a `Sculpture<4, 5, 1, 1>` (or more sensors) and `sculpture.begin()`; a non-zero `ConfigError` means the shape is a mechanism (`kConfigUnstable`), the sensors cannot see the loads (`kConfigUnobservable`) or the template sizes are too small (`kConfigNoMemory`). `TrussModel::indeterminacy()` tells you whether one snap will bring it down (0) or the load can find another way (above 0). A preset added to the library also gets a check in `presets_have_the_documented_size_and_are_determinate` and `solver_every_preset_is_in_equilibrium` ([test_truss.cpp](../tests/test_truss.cpp)) and a drawing in [Presets.h](../src/itruss/core/Presets.h); [Theory](THEORY.md) covers the statics.

### A new storage back end: `Storage`

`Settings` keeps its record in anything that stores bytes ([Settings.h](../src/itruss/app/Settings.h)):

```cpp
virtual uint8_t readByte(uint16_t address) = 0;
virtual void writeByte(uint16_t address, uint8_t value) = 0;
virtual void commit() = 0;  // flush on platforms that buffer writes
```

In `save()`, `Settings` reads each byte before writing it and only writes bytes that changed; `save()` and `erase()` each call `commit()` once at the end (`erase()` writes one byte). A back end over a page-buffered medium therefore only needs to write the page in `commit()`:

```cpp
class PagedStorage : public itruss::Storage {
 public:
  uint8_t readByte(uint16_t address) { return page_[address % sizeof(page_)]; }
  void writeByte(uint16_t address, uint8_t value) {
    page_[address % sizeof(page_)] = value;
    dirty_ = true;
  }
  void commit() {
    if (!dirty_) return;
    // write page_ to the medium here
    dirty_ = false;
  }

 private:
  uint8_t page_[64];
  bool dirty_ = false;
};
```

`Settings::size(cellCount)` tells you how many bytes the record needs from its `baseAddress`. A blank medium should read back as anything but a valid record (erased flash reads 0xFF, which fails the magic check). Reference implementations: `BoardStorage` in [Peripherals.h](../src/itruss/arduino/Peripherals.h), `fakes::MemoryStorage` in [fakes.h](../tests/fakes.h).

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

The sculpture is a `Sculpture<24, 48, 12, 12, true>`, the last argument keeping joint displacements for drawing. Plain C functions with the `sim_` prefix (`sim_init`, `sim_step`, `sim_set_load`, `sim_pixels` and so on) form the page's interface. The drivers that talk to real chips (`Hx711Bank`, `LoadCellArray`, `ToneSequencer`, `DfPlayer`), the console and the settings are not part of the module. See [Simulator](SIMULATOR.md).

## How it is tested

The core, drivers and app layers are tested on the desktop with 127 test cases, against hand calculations and against a behavioural model of the HX711; the same work-out is run on a simulated ATmega2560 and compared line by line with the desktop build; the WebAssembly module has its own smoke test. What each test covers, how to run them and what CI does is in [tests/README.md](../tests/README.md).

Version 3 has not yet been run on a physical sculpture. The arduino layer is the part the host tests cannot reach; it is compiled for the AVR boards and type-checked against the Arduino core API for the other families, and [First power-up](BRINGUP.md) is the procedure for checking it on real hardware.
