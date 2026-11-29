# Library reference

Everything a sketch author calls, grouped by what you are trying to do. Every class and function lives in namespace `itruss` (the presets in `itruss::presets`; the `ITRUSS_*` macros are global) and comes in with the one header `#include <InteractiveTruss.h>`; the sketches in [examples/](../examples) show the calls in context.

How the pieces fit together is in [ARCHITECTURE.md](ARCHITECTURE.md), the maths behind model mode in [THEORY.md](THEORY.md), and what the lights and sounds mean in [BEHAVIOUR.md](BEHAVIOUR.md).

> [!NOTE]
> The library logic is covered by 166 host test cases; the truss tests (27 cases) run a second time with the solver built as on the 2 KB boards. The examples are built locally with avr-gcc for Uno, Nano, Leonardo and Mega. Version 3 has not yet been run on a physical sculpture, and the builds for the other board families exist only as CI jobs that have not run yet (see [BOARDS.md](BOARDS.md)).

## Contents

- [Two ways to use it](#two-ways-to-use-it)
- [Describing a truss](#describing-a-truss)
- [Sensors](#sensors)
- [Behaviour tuning](#behaviour-tuning)
- [Outputs](#outputs)
- [Events](#events)
- [Reading state and driving it](#reading-state-and-driving-it)
- [Persistence](#persistence)
- [Memory and limits](#memory-and-limits)
- [Pins and build options](#pins-and-build-options)
- [Writing your own sink or adapter](#writing-your-own-sink-or-adapter)

## Two ways to use it

| | `DirectSculpture<Members>` | `Sculpture<Joints, Members, Loads, Sensors, Displacements>` |
|---|---|---|
| Mode | direct | model |
| Sensors | one load cell per member; member *i* shows cell *i* | a few cells anywhere in the truss |
| Geometry | none | described with [`TrussModel`](#describing-a-truss) or a preset |
| Solver | not used (the linker can drop it) | direct-stiffness solver and least-squares load estimator |
| Collapse | after `Behavior::directCollapseCount` snaps | when the remaining members form a mechanism |
| Start with | `begin(nowMs)` | `begin(nowMs)` |
| Examples | [Minimal](../examples/Minimal/Minimal.ino), [ClassicTriangle](../examples/ClassicTriangle/ClassicTriangle.ino) | [TwoCellTriangle](../examples/TwoCellTriangle/TwoCellTriangle.ino), [PrattBridge](../examples/PrattBridge/PrattBridge.ino), [Legacy2021Hardware](../examples/Legacy2021Hardware/Legacy2021Hardware.ino) |

Both are declared in [Sculpture.h](../src/itruss/core/Sculpture.h). `DirectSculpture<Members>` is `Sculpture<2, Members, 1, Members, false>` with three changes: `begin(nowMs)` calls `beginDirect(Members, nowMs)`, and it adds `setCapacity(member, tension, compression)` and `setCapacityAll(tension, compression)`, which set the virtual limits without a truss model.

Either way the sculpture is one object with the same wiring and lifecycle calls:

| Call | Does |
|---|---|
| `attachSensors(SensorArray*)` | where readings come from (usually a `LoadCellArray`); `sensors()` returns it |
| `attachPixels(PixelSink*)` | where light goes |
| `attachAudio(AudioSink*)` | where sound goes |
| `addMemberSensor(member)`, `addLoadSensor(loadPoint)` | model mode: where each sensor sits ([Sensors](#sensors)) |
| `truss()` | the `TrussModel` to describe (model mode) |
| `behavior()`, `lights()`, `sound()`, `structure()` | the parts, for tuning and reading state |
| `begin(nowMs)` | check and solve; returns a [`ConfigError`](#what-begin-returns) |
| `beginDirect(memberCount, nowMs)` | direct mode on a plain `Sculpture<>` |
| `update(nowMs)` | call on every pass of `loop()`; never blocks |
| `setTickMs(tickMs)` | how often the structure is recomputed (default 10 ms); lights render on their own `LightConfig::frameMs` |

`update()` polls the sensor array, copies reading *i* to structure sensor *i* (unless loads are being [injected](#injecting-loads-and-the-demo-player)), passes the array's `overloaded()` to `setSensorAlarm()` (also while loads are injected), steps the structure and the sound engine once per tick, and renders a light frame when one is due.

### Direct mode: one cell per member

This is [examples/Minimal](../examples/Minimal/Minimal.ino): three members, three HX711s on a shared clock, 12 LEDs per member.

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

The `ITRUSS_PIN_*` macros come from [BoardProfile.h](../src/itruss/boards/BoardProfile.h) ([Pins and build options](#pins-and-build-options)); [BOARDS.md](BOARDS.md) lists their values per board, and any pin numbers of your own work as well. `ITRUSS_REQUIRE_HX_PINS` stops the build if the board's list has fewer data pins than the sketch has cells. On an Uno this sketch uses 24500 B of flash (75 %) and 1025 B of static RAM.

### Model mode: a few cells, every member

This is [examples/TwoCellTriangle](../examples/TwoCellTriangle/TwoCellTriangle.ino) without its push button, serial console and stored settings. Two cells, in the two rafters, are enough to work out the load on the apex and from it the force in all three members.

```cpp
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>

using namespace itruss;

const uint8_t kCells = 2;
const uint8_t kPixelsPerMember = 12;
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
ITRUSS_REQUIRE_HX_PINS(kHxData, kCells);

ArduinoHal hal;
LoadCellArray<kCells> cells(hal, ITRUSS_PIN_HX_CLOCK, kHxData);
Adafruit_NeoPixel strip(3 * kPixelsPerMember, ITRUSS_PIN_PIXELS, NEO_GRB + NEO_KHZ800);
NeoPixelSink<Adafruit_NeoPixel> pixels(strip);
Buzzer<ITRUSS_PIN_BUZZER> buzzer;

Sculpture<3, 3, 2, kCells> sculpture;  // joints, members, load points, sensors

void setup() {
  strip.begin();
  strip.show();

  // 1. The truss: a 60-60-60 triangle on a pin and a roller. Only proportions matter.
  presets::equilateralTriangle(sculpture.truss(), 0.5f);
  sculpture.truss().setCapacityAll(20.0f, 12.0f);  // pounds

  // 2. The sensors, in the order of the cells: cell 0 in member 2, cell 1 in member 1.
  sculpture.addMemberSensor(2);
  sculpture.addMemberSensor(1);

  // 3. Hardware.
  cells.begin(millis());
  cells.setCalibrationAll(27470.0f);
  cells.reportTo(&sculpture.structure());
  sculpture.attachSensors(&cells);
  sculpture.attachPixels(&pixels);
  sculpture.attachAudio(&buzzer);
  // The strip runs A->B, B->C, C->A; member 2 is defined from A to C, so it is reversed.
  sculpture.lights().mapMember(0, 0 * kPixelsPerMember, kPixelsPerMember);
  sculpture.lights().mapMember(1, 1 * kPixelsPerMember, kPixelsPerMember);
  sculpture.lights().mapMember(2, 2 * kPixelsPerMember, kPixelsPerMember, true);
  sculpture.lights().config().maxMilliamps = 1500;

  // 4. Solve. Returns kConfigOk, or a reason (see "What begin() returns").
  sculpture.begin(millis());
  cells.tareAll();
}

void loop() {
  sculpture.update(millis());
}
```

The full example, with its tare button, is 31434 B of flash (97 %) and 1029 B of RAM on an Uno, where its console and stored settings are left out because `ITRUSS_BOARD_BIG` is 0, and the solver is built without pivoting (`ITRUSS_SOLVER_PIVOTING` 0, see [Pins and build options](#pins-and-build-options)). It does not fit a Nano, whose bootloader leaves 30720 B (714 bytes short), or a Leonardo, which leaves 28672 B for sketches and on which it needs 34438 B.

## Describing a truss

Model mode needs a planar, pin-jointed truss: joints, members between them, supports, and the load points where people push or hang weight. Use `sculpture.truss()`, which returns a `TrussModel&` ([TrussModel.h](../src/itruss/core/TrussModel.h)).

Conventions used throughout the library:

- x points right, y points up, in any consistent length unit. Only proportions affect member forces.
- Member force is positive in tension, negative in compression.
- A load point is a joint plus a unit direction. A positive load pushes the joint along that direction.
- Capacities are positive magnitudes in the unit the load cells are calibrated in (the examples use pounds).

### `TrussModel`

| Function | Returns | Notes |
|---|---|---|
| `void clear()` | | removes every joint, member and load point, and clears `overflowed()` |
| `uint8_t addJoint(float x, float y)` | index, or `kNone` if storage is full | new joints are free (`kFree`) |
| `uint8_t addMember(uint8_t a, uint8_t b, float rigidity = 1.0f)` | index, or `kNone` | `kNone` if storage is full, a joint index is invalid, `a == b`, or `rigidity` is not positive. `rigidity` is EA; only ratios matter. Rigidities up to 100 : 1 apart are tested, on presets of 2 to 30 panels; further apart, the solver (with pivoting, as on most boards) starts to take large sound trusses for mechanisms: 30-panel presets from 150 : 1, presets of 20 to 30 panels at 1000 : 1 ([Telling a mechanism from a structure](ARCHITECTURE.md#telling-a-mechanism-from-a-structure)). New members have no limit (`kNoLimit`) |
| `uint8_t addLoad(uint8_t joint, float dx, float dy)` | index, or `kNone` | `kNone` if storage is full or the joint index is invalid; the direction is normalised for you; a zero direction is rejected |
| `uint8_t addVerticalLoad(uint8_t joint)` | as `addLoad` | `addLoad(joint, 0.0f, -1.0f)`: a positive load pushes straight down |
| `bool overflowed() const` | | `true` once a joint, member or load point was refused because the storage was full, or a preset found the storage too small. `begin()` then returns `kConfigNoMemory` instead of solving a truss with pieces missing |
| `void markOverflowed()` | | sets that flag; for presets of your own ([ARCHITECTURE.md](ARCHITECTURE.md#a-new-truss-preset)) |
| `bool setFixity(uint8_t joint, uint8_t fixity)` | `false` for an invalid joint | `fixity` is a combination of the `Fixity` flags |
| `bool pin(uint8_t joint)` | | `setFixity(joint, kPinned)` |
| `bool roller(uint8_t joint)` | | `setFixity(joint, kFixY)`: a roller on a horizontal surface |
| `bool setCapacity(uint8_t member, float tension, float compression)` | `false` for an invalid member or a value that is not positive | the virtual snap limits of one member |
| `void setCapacityAll(float tension, float compression)` | | the same limits for every member added so far |
| `void setCapacityBySlenderness(float tension, float compressionAtRef, float refLength)` | | tension limit for all; buckling limit `compressionAtRef * (refLength / L)^2`, capped at `tension` |
| `uint8_t restraintCount() const` | | number of restrained degrees of freedom |
| `int16_t indeterminacy() const` | | `members + restraints - 2 * joints`: 0 = determinate (any snap is a collapse), > 0 = redundant, < 0 = mechanism |
| `float memberLength(uint8_t member) const` | 0 for an invalid member | |
| `bool memberAxis(uint8_t member, float& cosine, float& sine, float& length) const` | `false` for an invalid or zero-length member | unit vector from joint `a` to joint `b` |

Read-only accessors: `jointCount()`, `memberCount()`, `loadCount()`, `maxJoints()`, `maxMembers()`, `maxLoads()`, and `joint(i)`, `member(i)`, `load(i)`, which return the `Joint`, `Member` and `LoadPoint` structs below.

| Enum `Fixity` | Value | Meaning |
|---|---|---|
| `kFree` | 0 | free joint |
| `kFixX` | 1 | horizontal movement prevented |
| `kFixY` | 2 | vertical movement prevented |
| `kPinned` | 3 | both prevented |

| Struct | Fields |
|---|---|
| `Joint` | `float x`, `float y`, `uint8_t fixity` |
| `Member` | `uint8_t a`, `uint8_t b`, `float rigidity`, `float tensionCapacity`, `float compressionCapacity` |
| `LoadPoint` | `uint8_t joint`, `float dx`, `float dy` (unit direction of a positive load) |

Set capacities after adding the members: `setCapacityAll()` and `setCapacityBySlenderness()` only touch members that already exist. A member left at `kNoLimit` never snaps. If you change capacities through `truss()` after `begin()`, call `structure().capacitiesChanged()` so that the automatic "hands off" threshold follows the weakest member ([Behavior](#behavior), `quietForce`).

A hand-built truss: the triangle of `presets::equilateralTriangle(model, 0.5f)`, with only the downward load point:

```cpp
TrussModel& t = sculpture.truss();
t.clear();
const uint8_t a = t.addJoint(0.0f, 0.0f);
const uint8_t b = t.addJoint(0.5f, 0.0f);
const uint8_t c = t.addJoint(0.25f, 0.433f);
t.addMember(a, b);   // member 0
t.addMember(b, c);   // member 1
t.addMember(a, c);   // member 2
t.pin(a);
t.roller(b);
t.addVerticalLoad(c);
t.setCapacityAll(20.0f, 12.0f);
```

### Presets

`itruss::presets::` ([Presets.h](../src/itruss/core/Presets.h), [Presets.cpp](../src/itruss/core/Presets.cpp)) fill a `TrussModel` with a ready-made geometry. Each one clears the model first, puts a pin on joint 0 (the left end) and a roller on the right-hand support, and returns `false` if a parameter is out of range or the storage is too small. On `false` the model is left empty. `begin()` then returns `kConfigNoMemory` if the storage was too small (the preset marks the model as overflowed) and `kConfigEmpty` if a parameter was out of range; check the return value if you change the template sizes.

None of them sets capacities: call `setCapacityAll()` or `setCapacityBySlenderness()` afterwards.

| Function | Joints | Members | Load points | Requirements |
|---|---|---|---|---|
| `bool triangle(TrussModel& model, float base, float height, float apexAt = 0.5f)` | 3 | 3 | 2, or 1 (see below) | `base > 0`, `height > 0`; storage for 3 joints, 3 members and at least 1 load point |
| `bool equilateralTriangle(TrussModel& model, float side)` | 3 | 3 | 2, or 1 | `triangle(model, side, side * 0.8660254f, 0.5f)` |
| `bool warren(TrussModel& model, uint8_t panels, float panelLength, float height)` | 2p + 1 | 4p - 1 | p - 1 | 2 <= p <= 60 |
| `bool pratt(TrussModel& model, uint8_t panels, float panelLength, float height, bool crossBrace = false)` | 2p | 4p - 3 (+ 2) | p - 1 | p even, 4 <= p <= 60 |
| `bool howe(TrussModel& model, uint8_t panels, float panelLength, float height, bool crossBrace = false)` | 2p | 4p - 3 (+ 2) | p - 1 | as `pratt` |

Here p is `panels`. The numbering matters because the LED strip has to be laid in member order or mapped with `mapMember()`, and because `addMemberSensor()` and `addLoadSensor()` take these indices.

#### `triangle` and `equilateralTriangle`

```text
            2
           / \          members: 0 = bottom tie (0-1)
        [2]   [1]                1 = right rafter (1-2)
         /     \                 2 = left rafter (0-2)
        0--[0]--1       loads:   0 = straight down on the apex
       pin    roller             1 = sideways (+x) on the apex, if there is room
```

| Joint | Position | Support |
|---|---|---|
| 0 | (0, 0) | pin |
| 1 | (`base`, 0) | roller |
| 2 | (`base * apexAt`, `height`) | free |

Load point 1 is added only if the model has room for two load points. With `Sculpture<3, 3, 1, ...>` the triangle gets load point 0 alone and `begin()` returns `kConfigOk`: a sculpture with one load cell, say in a rafter, that answers being pushed down (test `structure_a_triangle_with_one_load_point_and_one_cell`).

#### `warren`

```text
          p+1 ----- p+2 ----- p+3         top joints, one above each panel centre
          /  \      /  \      /  \
         /    \    /    \    /    \
        0 ----- 1 ----- 2 ----- 3          bottom joints 0..p
```

| Item | Numbering |
|---|---|
| Bottom joints | 0 to p, at x = i × `panelLength`, y = 0. Pin on 0, roller on p |
| Top joints | p + 1 + i for panel i (0 to p - 1), at x = (i + 0.5) × `panelLength`, y = `height` |
| Members 0 to p - 1 | bottom chord, left to right: member i joins i and i + 1 |
| Members p to 2p - 2 | top chord, left to right: joins p + 1 + i and p + 2 + i |
| Members 2p - 1 to 4p - 2 | diagonals, two per panel, left to right: for panel i, first i to p + 1 + i, then p + 1 + i to i + 1 |
| Load points 0 to p - 2 | load point k pushes down on bottom joint k + 1 |

#### `pratt` and `howe`

```text
            p+1 --- p+2 --- p+3 --- p+4 --- p+5       top joints above bottom 1..p-1
           / |  \    |  \    |    /  |    /  | \
          /  |   \   |   \   |   /   |   /   |  \
         0 - 1 ----- 2 ----- 3 ----- 4 ----- 5 - 6     bottom joints 0..p
```

| Item | Numbering |
|---|---|
| Bottom joints | 0 to p, at x = i × `panelLength`, y = 0. Pin on 0, roller on p |
| Top joints | p + i sits above bottom joint i, for i = 1 to p - 1 (so p + 1 to 2p - 1) |
| Members 0 to p - 1 | bottom chord: member i joins i and i + 1 |
| Members p to 2p - 3 | top chord, left to right: joins p + i and p + i + 1, for i = 1 to p - 2 |
| Member 2p - 2 | left end post, 0 to p + 1 |
| Member 2p - 1 | right end post, p to 2p - 1 |
| Members 2p to 3p - 2 | verticals: member 2p - 1 + i joins bottom i and top p + i, for i = 1 to p - 1 |
| Members 3p - 1 to 4p - 4 | one diagonal in each interior panel i (between bottom i and i + 1), i = 1 to p - 2, left to right |
| Members 4p - 3 and 4p - 2 | only with `crossBrace`: the second diagonal in centre panels p/2 - 1 and p/2 |
| Load points 0 to p - 2 | load point k pushes down on bottom joint k + 1 |

Diagonal direction, for panel i:

| | Left half (i < p/2) | Right half (i >= p/2) |
|---|---|---|
| `pratt` | p + i to i + 1 (slopes down towards mid-span: tension under a downward load) | i to p + i + 1 |
| `howe` | i to p + i + 1 (mirrored: compression) | p + i to i + 1 |
| cross brace | the other diagonal of the same panel | the other diagonal of the same panel |

For example `presets::pratt(sculpture.truss(), 6, 0.30f, 0.30f, true)`, used by [PrattBridge](../examples/PrattBridge/PrattBridge.ino) and SimulatedDemo, gives 12 joints, 23 members and 5 load points: bottom chord 0-5, top chord 6-9, end posts 10 (0-7) and 11 (6-11), verticals 12-16, diagonals 17 (7-2), 18 (8-3), 19 (3-10), 20 (4-11), cross braces 21 (2-9) and 22 (9-4). Its indeterminacy is 2, so it survives a snap in a braced panel; without `crossBrace` it is determinate.

## Sensors

### `LoadCellArray<Count>`

`LoadCellArray<Count>` ([LoadCellArray.h](../src/itruss/drivers/LoadCellArray.h)) is a set of HX711 load-cell amplifiers that the sculpture reads through the `SensorArray` interface. It holds its own storage. Pick a constructor by how the clocks are wired ([WIRING.md](WIRING.md)):

```cpp
// All amplifiers share one clock pin: Count + 1 pins in total.
LoadCellArray(Hal& hal, uint8_t sharedClockPin, const uint8_t* dataPins);

// Every amplifier has its own clock pin (the wiring of the 2021 build).
LoadCellArray(Hal& hal, const uint8_t* clockPins, const uint8_t* dataPins);
```

```cpp
ArduinoHal hal;
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
LoadCellArray<3> cells(hal, ITRUSS_PIN_HX_CLOCK, kHxData);    // shared clock

const uint8_t kHxClock[3] = {8, 10, 13};                       // Legacy2021Hardware
const uint8_t kHxDataLegacy[3] = {9, 11, 12};
LoadCellArray<3> legacyCells(hal, kHxClock, kHxDataLegacy);    // one clock per chip
```

The constructors only store pin numbers; nothing touches the hardware until `begin()`. The calls (all on `LoadCellArrayBase`, which every `LoadCellArray<Count>` is):

| Function | Does |
|---|---|
| `void begin(uint32_t nowMs, uint8_t gain = 128)` | configures the pins. `gain` is 128 or 64 (input A) or 32 (input B). The first conversions are thrown away while the amplifiers settle: 2 at gain 128, 5 at gain 64 or 32 |
| `void setCalibrationAll(float countsPerUnit)` | the same scale for every cell; each cell keeps its own zero |
| `void setRatedCapacityAll(float rated)` | the cells' real physical rating, in force units; enables the overload alarm. 0 = unknown (the default: no alarm) |
| `void setZeroTrackingAll(float window, uint16_t holdMs = 4000)` | once a cell has stayed within `window` of zero for `holdMs`, its zero follows the reading slowly: by the clock, with a time constant of 60 s, and never further than 4 × `window` from where the last tare or `setCalibration()` put it. 0 = off (the default) |
| `void setSmoothingAll(float alpha)` | smoothing per sample, clamped to 0.02 to 1 (1 = none). Default 0.5 |
| `void tareAll(uint8_t samples = 8)` | non-blocking zero of every cell over `samples` conversions; a cell that is not answering is not waited for. A tare is not kept for later: a cell that faults while its tare is running, or that is out (missing, railed or frozen) when the tare is asked for, keeps the zero it had. Only a cell that has not been tared since power-up, whose zero is anybody's guess, is tared from its first conversions when it comes back |
| `bool taring() const` | a tare started by `tareAll()` is still running |
| `bool calibrate(uint8_t index, float knownForce, uint32_t nowMs)` | calibrates one cell against a known signed force and raises `kEventCalibrated` |
| `void reportTo(Structure* structure)` | lets the array raise `kEventTare` and `kEventCalibrated` through the structure, so the lights flash and the buzzer beeps |
| `LoadCell& cell(uint8_t index)` | one cell, for per-cell settings |
| `Hx711Bank& bank()` | the raw driver (the [SelfTest](../examples/SelfTest/SelfTest.ino) example reads raw counts through it) |
| `count()`, `poll(nowMs)`, `read(index, force)`, `overloaded()` | the `SensorArray` interface; `Sculpture::update()` calls these |

The overload flag of a cell rises at 90 % of its rated capacity and clears below 80 % ([LoadCell.cpp](../src/itruss/drivers/LoadCell.cpp)). It stays up while the input is beyond the range of the ADC (what a gross overload looks like) and is cleared when the cell goes missing.

Per-cell settings go through `cell(i)`, a `LoadCell` ([LoadCell.h](../src/itruss/drivers/LoadCell.h)):

| `LoadCell` function | Does |
|---|---|
| `void setCalibration(float countsPerUnit, int32_t zero)` | scale in ADC counts per force unit, and the zero in counts. Choose the sign of the scale so that tension reads positive. A scale of (almost) zero is ignored |
| `void tare(uint8_t samples = 8)` | zero this cell only (no tare event), with the same rules as `tareAll()` |
| `bool calibrate(float knownForce)` | derive the scale from the force acting now; `false` if the cell is faulted, has fewer than 3 samples, is taring, `knownForce` is zero, or it reads under 400 counts from zero. Raises no event: use `LoadCellArrayBase::calibrate()` for the flash and beep |
| `void setRatedCapacity(float rated)`, `void setSmoothing(float alpha)`, `void setZeroTracking(float window, uint16_t holdMs = 4000)` | per-cell versions of the `...All()` calls |
| `float force() const` | calibrated force; 0 while a tare runs |
| `bool valid() const`, `uint8_t fault() const` | health: `LoadCell::kFaultNone`, `kFaultMissing`, `kFaultRailed`, `kFaultFrozen` |
| `bool overloaded() const` | near the rated capacity |
| `countsPerUnit()`, `zero()`, `ratedCapacity()`, `filteredCounts()`, `lastRaw()`, `taring()` | readback |
| `void addSample(int32_t raw, uint32_t nowMs)`, `void markMissing()` | feed the cell yourself when it is not part of a `LoadCellArray`: a new conversion (sign-extended 24-bit), or "the ADC did not deliver within its timeout" ([ARCHITECTURE.md](ARCHITECTURE.md#a-new-sensor-front-end-sensorarray-and-hal)) |
| `bool takeTareDone()` | `true` once after a tare completed; reading it clears it. A `LoadCellArray` reads it on every `poll()`, so use it only on a cell you feed yourself |

```cpp
cells.begin(millis());
cells.setCalibrationAll(27470.0f);               // a starting value for all
cells.cell(2).setCalibration(-19470.0f, 0);      // one cell is different (and mounted reversed)
cells.setRatedCapacityAll(110.0f);               // 50 kg cells: alarm at 90 % of this
cells.setZeroTrackingAll(0.1f);
cells.reportTo(&sculpture.structure());
```

How to find the numbers is in [CALIBRATION.md](CALIBRATION.md).

### Saying where the sensors are

In model mode the structure has to know what each cell measures. Add the sensors in the same order as the cells in the array: structure sensor *i* is fed from cell *i*.

| Function | Sensor kind | Reads |
|---|---|---|
| `uint8_t addMemberSensor(uint8_t member)` | `kSensorMember` | the axial force of a member (cell built into the member) |
| `uint8_t addLoadSensor(uint8_t loadPoint)` | `kSensorLoad` | the load at a load point (push pad, hanger) |

Both return the sensor index, or `kNone` once the `Sensors` template size is used up. Indices are checked by `begin()`: a sensor on a member or load point that does not exist makes it return `kConfigBadSensor`. `structure().clearSensors()` forgets them all.

A load sensor reads positive when it pushes the joint along the load point's direction; with the presets' downward load points, a hanger pulling down reads positive ([PrattBridge](../examples/PrattBridge/PrattBridge.ino)).

The sensors must be able to tell the load points apart: at least as many independent sensors as load points. Extra sensors average out noise. [THEORY.md](THEORY.md) explains the least-squares estimate.

In direct mode there is nothing to add: `beginDirect()` makes sensor *i* the member sensor of member *i*.

### When a sensor fails

A cell is declared faulty, and `read()` returns `false` for it, when:

| Fault | Condition |
|---|---|
| `kFaultMissing` | no conversion within the HX711 timeout (600 ms by default, `bank().setTimeoutMs()`); the conversions of an amplifier that has lost its standing (below) do not count |
| `kFaultRailed` | 4 conversions in a row at the end of the ADC range |
| `kFaultFrozen` | the same conversion result repeated 12 times in a row (13 identical conversions) |

A faulty cell recovers by itself when it delivers good data again. Nothing blocks on a missing amplifier: `poll()` always returns at once. Amplifiers on a shared clock are read together, so the group waits for each of them, but not for long:

- Until an amplifier has delivered its first conversion after `begin()` or `bank().powerUp()`, the group waits for it up to the timeout, on purpose: a chip that is still settling after power-up must not be called late. If it is still silent then, it is reported missing and the others carry on without it.
- After that, an amplifier that is more than 250 ms late loses its standing at once, and the others carry on without it. It is reported missing when the timeout has passed since its last conversion that counted.

Either way it counts again only after 3 conversions in a row (5 at gain 64 or 32, because an amplifier that lost power starts again at channel A, gain 128, and has to settle as after power-up), less than 250 ms apart, so an amplifier with a loose wire that answers now and then is reported missing and cannot slow its neighbours down ([Hx711Bank.h](../src/itruss/drivers/Hx711Bank.h)). After `bank().powerUp()` the first conversions are thrown away again, as after `begin()`.

When a reading becomes invalid the structure raises `kEventSensorLost` (index = sensor) and treats that sensor as 0; when it recovers, `kEventSensorBack`. A reading that is not a finite number (NaN, infinity) counts as invalid. What follows depends on the mode:

- **Model mode.** The load estimator is rebuilt from the remaining sensors. If they can still resolve the load points, the sculpture carries on and the lost cell's member is simply inferred. If not, the structure enters `kStateFault`, raises `kEventFault`, shows no forces, and blinks amber. When enough sensors are back it raises `kEventFaultCleared` and goes back to where the fault cut in: `kStateActive` if members are broken and the rest still stands, `kStateCollapsed` if what is left is a mechanism, otherwise `kStateRest`. During a fault `heal()` mends the members without the heal show (the fault stays on show) and `snapMember()` is refused. A fault that cuts into a heal ends it; no member is left half-welded.
- **Direct mode.** Only the member of the lost cell is affected: its `MemberState::faulted` is set, it shows 0, and its pixels blink amber. There is no `kStateFault`.

## Behaviour tuning

### `Behavior`

`sculpture.behavior()` returns the `Behavior` struct ([Structure.h](../src/itruss/core/Structure.h)) that drives the failure state machine. Change fields before or after `begin()`; they are read on every update (except `quietForce`, below).

| Field | Type | Default | Meaning |
|---|---|---|---|
| `warnRatio` | `float` | 0.70 | utilization where a member starts to complain (`kMemberWarning`) |
| `criticalRatio` | `float` | 0.90 | utilization where it looks about to go (`kMemberCritical`) |
| `instantSnapRatio` | `float` | 1.30 | above this a member snaps without waiting for `snapDwellMs` |
| `quietForce` | `float` | 0 | loads below this count as hands off. 0 = automatic: 4 % of the smallest member capacity, or 0.2 if no member has a limit. Read when `begin()` runs; the automatic value is worked out again by `structure().capacitiesChanged()`, which `setDirectCapacity()` and the console's `limit` call for you |
| `restTimeoutMs` | `uint32_t` | 8000 | quiet time before the structure returns to rest |
| `snapDwellMs` | `uint16_t` | 150 | time above the limit before a snap; filters out knocks |
| `healDelayMs` | `uint16_t` | 2500 | quiet time before a broken structure heals itself; a member that broke while nobody was touching heals this long after the break |
| `healAnimMs` | `uint16_t` | 1500 | duration of the heal phase |
| `smoothingMs` | `uint16_t` | 70 | time constant of the displayed force; 0 = no smoothing |
| `directCollapseCount` | `uint8_t` | 0 | direct mode only: collapse after this many snaps; 0 = never |
| `snapEnabled` | `bool` | `true` | `false` = colours only: no member snaps under load (`snapMember()` and the console's `break` still work) |
| `autoHeal` | `bool` | `true` | `false` = stays broken until `heal()` is called |

Utilization is |force| / capacity, using the tension or compression capacity according to the sign of the force; 1.0 is at the limit. A load counts as a touch once it exceeds 1.5 × the quiet force. A collapse stays on show for at least 2.5 s, and no new snap can happen for 0.6 s after a heal ends ([Structure.cpp](../src/itruss/core/Structure.cpp)). [BEHAVIOUR.md](BEHAVIOUR.md) describes the states this produces.

### `LightConfig`

`sculpture.lights().config()` returns the `LightConfig` struct ([LightEngine.h](../src/itruss/core/LightEngine.h)).

| Field | Type | Default | Meaning |
|---|---|---|---|
| `maxMilliamps` | `uint16_t` | 0 | supply budget for the LEDs in mA; frames are dimmed to stay under it. 0 = no limit |
| `milliampsPerChannel` | `uint8_t` | 20 | current of one colour channel at full duty (20 for WS2812B) |
| `brightness` | `uint8_t` | 255 | master brightness, 0 to 255 |
| `restGlow` | `uint8_t` | 28 | brightness of an unloaded member |
| `minLoadGlow` | `uint8_t` | 48 | brightness at the lightest detectable load |
| `frameMs` | `uint8_t` | 20 | minimum time between frames |
| `flow` | `bool` | `true` | animate the direction of the force |
| `attract` | `bool` | `true` | animate while resting |
| `gamma` | `bool` | `true` | perceptual brightness correction |
| `bootSweep` | `bool` | `true` | red, green, blue wipe at power-up (a wiring check) |

Set `maxMilliamps` to what your supply can spare; the estimate of the last frame is `lights().lastMilliamps()`. With an Adafruit NeoPixel strip, leave the strip's own `setBrightness()` alone and use `brightness` here. `lights().flash(r, g, b, durationMs, nowMs)` puts a brief full-strip flash over everything (the tare confirmation uses it).

### `SoundConfig`

`sculpture.sound().config()` returns the `SoundConfig` struct ([SoundEngine.h](../src/itruss/core/SoundEngine.h)).

| Field | Type | Default | Meaning |
|---|---|---|---|
| `creakDensity` | `uint8_t` | 128 | 0 = no creaking, 128 = default, 255 = very talkative |
| `touchChime` | `bool` | `true` | play `kSoundTouch` when the structure is first loaded |
| `enabled` | `bool` | `true` | master mute |

`sound().seed(uint32_t)` reseeds the random generator behind the creaks. The sounds themselves (`SoundId`, `kSoundBoot` to `kSoundTare`) are listed in [SOUND.md](SOUND.md).

### Palettes

| `PaletteId` | Value | Look |
|---|---|---|
| `kPaletteEmberIce` | 0 | red-hot tension, ice-blue compression (default) |
| `kPaletteClassic` | 1 | red tension, green compression, as in the 2020/2021 builds |
| `kPaletteAmberAzure` | 2 | amber and azure: the safest pair for colour-blind visitors |
| `kPaletteNeon` | 3 | magenta and lime |
| `kPaletteCount` | 4 | number of built-in palettes |

```cpp
sculpture.lights().setPalette((uint8_t)kPaletteClassic);
```

An id outside the range selects `kPaletteEmberIce`. `paletteId()` returns the current id (`kPaletteCount` for a custom palette) and `palette()` the colours.

A custom `Palette` has two four-step ramps (light load, medium, heavy, at the limit), a rest tint and the colour of the heal seam, each an `Rgb {r, g, b}`:

```cpp
const Palette kMyPalette = {
    {{255, 0, 0}, {255, 40, 0}, {255, 120, 0}, {255, 255, 255}},  // tension
    {{0, 0, 255}, {0, 80, 255}, {0, 160, 255}, {255, 255, 255}},  // compression
    {40, 40, 40},                                                 // rest
    {255, 255, 255}};                                             // heal

sculpture.lights().setPalette(kMyPalette);
```

`setPalette(const Palette&)` copies the colours. [`Settings`](#persistence) does not store the colours of a custom palette: a record saved while one is in use leaves the palette alone when it is loaded, so the sketch's own `setPalette()` call stands.

### Mapping pixels to members

Each member owns a run of pixels, a `Segment {first, count, reversed}`, laid from joint `a` towards joint `b`. Until it is mapped a member has no pixels.

| Function | Does |
|---|---|
| `bool mapMember(uint8_t member, uint16_t first, uint16_t count, bool reversed = false)` | pixels `[first, first + count)` belong to `member`; `reversed = true` if the strip runs from joint `b` to joint `a`. `false` if `member` is beyond the `Members` size |
| `void mapEvenly(uint8_t memberCount, uint16_t pixelsPerMember)` | consecutive runs of `pixelsPerMember`, in member order, none reversed |
| `const Segment& segment(uint8_t member) const` | the current mapping |

The direction matters for the flow animation and for where a snap breaks. The [model-mode sketch](#model-mode-a-few-cells-every-member) reverses member 2 because the strip runs C to A along a member defined from A to C. With discrete LEDs, map one "pixel" per member: `mapEvenly(kMembers, 1)`.

## Outputs

### Pixel sinks

Both are in [Pixels.h](../src/itruss/arduino/Pixels.h) (Arduino builds only).

**`NeoPixelSink<Strip>`** wraps an addressable strip object, normally `Adafruit_NeoPixel`, or any class with `numPixels()`, `setPixelColor(n, r, g, b)`, `clear()`, `getPixels()` and `show()`. The library does not depend on an LED library; include it in your sketch.

```cpp
explicit NeoPixelSink(Strip& strip, uint8_t bytesPerPixel = 3);  // 4 for RGBW strips
```

```cpp
Adafruit_NeoPixel strip(36, ITRUSS_PIN_PIXELS, NEO_GRB + NEO_KHZ800);
NeoPixelSink<Adafruit_NeoPixel> pixels(strip);
// setup():
strip.begin();
strip.show();
sculpture.attachPixels(&pixels);
```

On AVR boards the strip library holds interrupts off while it sends, 10 µs per byte (30 µs per RGB LED). The interrupt that counts `millis()` can be held back once; when a frame takes more than 1024 µs, `millis()` loses the rest: with the 230 LEDs of the bridge it counted 708 ms in 1000 ms in the simavr simulator. On a Mega (`ITRUSS_FIX_MILLIS`, see [Pins and build options](#pins-and-build-options)) `show()` adds the lost time back to the core's millisecond count; with that, the simulator counted 1002 ms in 1002 ms. On an Uno-class board the strips are short and nothing is done: at 10 µs a byte, less the first 1024 µs of each frame, `millis()` loses about 0.3 % with the 36 LEDs of the triangle examples and 0.9 % with 40, at 50 frames a second. On an AVR, bytes that reach the UART while a long strip is being written can be lost, because it holds only two: check the console's reply, and type the command again if it is wrong (a lost byte can turn `power 1500` into `power 150`). On the ESP32 the strip library sends with the RMT peripheral and leaves interrupts on. On most other 32-bit boards it holds them off while it sends, as on an AVR (on the RP2040 while it feeds the PIO); what that costs `millis()` and the serial port there, and on the Nano Every, where `show()` does not correct `millis()`, has not been measured ([BOARDS.md](BOARDS.md#an-led-strip-on-an-avr)).

**`DiscreteLeds<Count>`** drives plain LEDs: each "pixel" is up to three LEDs on their own pins, one `LedPins {red, green, blue}` per member. Use `kNone` for a colour that is not fitted.

```cpp
explicit DiscreteLeds(const LedPins* pins, bool activeLow = false);
```

| Function | Does |
|---|---|
| `void begin()` | sets the pins as outputs, LEDs off |
| `void service()` | software dimming of pins without hardware PWM; call on every pass of `loop()` if any LED is on such a pin |
| `static bool softwareDimmed(uint8_t pin)` | `true` if that pin is dimmed in software |

PWM pins are dimmed with `analogWrite()`. Software dimming is weighted by time: `service()` keeps account, with `micros()`, of how long each pin has been on against how long it should have been, and the pin is on while light is owed. The average is right whatever the timing of `loop()`, but a pin is switched only when `service()` runs, so at very low brightness a long pass of `loop()` (an LCD update, a long LED strip, a serial command) can show as a shimmer. Prefer PWM pins.

`DiscreteLedSink` is the same class with caller-provided working memory, one `LedState` (16 bytes) per member:

```cpp
DiscreteLedSink(const LedPins* pins, LedState* state, uint8_t count, bool activeLow = false);
```

```cpp
const LedPins kLeds[3] = {{30, 31, 32}, {33, 34, 35}, {36, 37, 38}};
DiscreteLeds<3> leds(kLeds);
// setup():
leds.begin();
sculpture.attachPixels(&leds);
sculpture.lights().mapEvenly(3, 1);
sculpture.lights().setPalette((uint8_t)kPaletteClassic);
// loop():
leds.service();
```

### Audio sinks

**`Buzzer<Pin>`** ([ArduinoHal.h](../src/itruss/arduino/ArduinoHal.h)) plays every sound as a short tone sequence on one pin, fixed when the sketch is compiled: a piezo buzzer, or a small speaker behind a transistor. Every example with a buzzer uses it.

```cpp
Buzzer<ITRUSS_PIN_BUZZER> buzzer;
sculpture.attachAudio(&buzzer);
```

| Board | Pin | Tone made by |
|---|---|---|
| ATmega328P / 168 (Uno, Nano, Pro Mini), ATmega32U4 (Leonardo, Micro; not a Teensy 2.0, whose pins are numbered differently) | 9 | Timer 1 in hardware |
| ATmega2560 / 1280 (Mega) | 11 | Timer 1 in hardware |
| any other pin or board, or with `ITRUSS_BUZZER_USE_TONE` defined | any | `tone()` |

On Timer 1's output pin the timer makes the square wave by itself (fast PWM mode 15, toggle on compare, prescaler 8). No interrupt routine is involved, so the tone stays clean while the LED strip is written, and the sketch is smaller than with `tone()`: by 1044 bytes on an Uno for Minimal and ClassicTriangle alike, and on a Mega by 1532 bytes for Minimal and 1534 for ClassicTriangle. The timer is borrowed for each tone and put back as it was, with its counter at 0, in the rests between notes and when the sound ends. While a tone sounds, `analogWrite()` stops on the other pin that takes its PWM from Timer 1: pin 10 on the boards of the first row (Uno, Nano, Leonardo and the rest), pin 12 on a Mega. Timer 1's third output, on pin 13 of a Mega (pin 11 of a Leonardo or Micro), stops as well, but the AVR core drives `analogWrite()` on that pin from Timer 0, which carries on. The Servo library takes Timer 1 on the boards of the first row, so it cannot be used alongside there; on a Mega it uses Timer 5 for its first 12 servos and Timer 1 only from the 13th. To use `tone()` instead, `#define ITRUSS_BUZZER_USE_TONE` before including the library; `tone()` runs on Timer 2, or Timer 3 on the ATmega32U4. On these AVR boards the board profiles put `ITRUSS_PIN_BUZZER` on Timer 1's pin (9; 11 on a Mega).

**`BuzzerAudio`** is the same with the pin chosen at run time, always through `tone()`:

```cpp
BuzzerAudio buzzer(pin);
```

Both are a `ToneSequencer` ([ToneSequencer.h](../src/itruss/drivers/ToneSequencer.h)), bound to a `FixedTonePin<Pin>` or a `TonePin`; they also offer `busy()` and `current()`. For any other tone source, implement [`ToneOutput`](#writing-your-own-sink-or-adapter) and construct `ToneSequencer(ToneOutput& output)` yourself.

**`DfPlayer`** ([DfPlayer.h](../src/itruss/drivers/DfPlayer.h)) plays the sample pack from a DFPlayer Mini module over a serial line. It needs only the board's TX pin. Copy `extras/sounds/sdcard/mp3` to the card ([SOUND.md](SOUND.md)).

| Member | Does |
|---|---|
| `explicit DfPlayer(ByteSink& port)` | `port` is usually a `StreamPort` around `Serial1` or a `SoftwareSerial` |
| `void begin(uint8_t volume, uint32_t nowMs)` | volume 0 to 30; the module is given 1.5 s to index the card before the first command |
| `void setVolume(uint8_t volume)` | values above 30 are clamped; sent ahead of anything waiting to be played |
| `void play(uint8_t sound, uint8_t intensity, uint8_t place)`, `void update(uint32_t nowMs)` | the `AudioSink` interface; the sculpture calls them |
| `uint16_t creakGapMs` | minimum time between two creak samples (default 1100) |
| `static void buildFrame(uint8_t command, uint16_t parameter, uint8_t* out10)` | one 10-byte command frame (used by the unit tests) |

```cpp
StreamPort dfPort(Serial1);
DfPlayer audio(dfPort);
// setup():
Serial1.begin(9600);  // ESP32 family: Serial1.begin(9600, SERIAL_8N1, ITRUSS_PIN_DF_RX, ITRUSS_PIN_DF_TX)
audio.begin(24, millis());
sculpture.attachAudio(&audio);
```

On the ESP32 family pass the pins: `Serial1`'s own defaults are the flash pins (core 2.x) or pins the board profile already uses (core 3.x). [PrattBridge](../examples/PrattBridge/PrattBridge.ino) shows both forms.

The module plays one file at a time. The two set-up commands (play from the card, volume) are never lost, whatever is asked for while the module starts; after them there is one slot for the next sound. Commands go out at least 60 ms apart.

| Priority | Sounds |
|---|---|
| 5 | alarm |
| 4 | collapse |
| 3 | snap, buckle, fault |
| 2 | boot, heal |
| 1 | touch, warning, tare |
| 0 | creak |

A sound replaces one of the same or lower priority at once and is dropped while a higher one plays. The sound that is playing is not started again (so the alarm plays to its end). A creak plays only when nothing else does, and at most every `creakGapMs`. How long a sound keeps the player busy is counted from when its command was actually sent.

The DFPlayer protocol is covered by unit tests but has not been run against a physical module ([BRINGUP.md](BRINGUP.md)).

### LCD status display

`StatusDisplay` ([StatusDisplay.h](../src/itruss/app/StatusDisplay.h)) shows the two busiest members on a 16x2 or 20x2 character LCD, such as `M03 T 12.3lb 87%`. It talks to the display through `CharDisplay`; `LcdDisplay<Lcd>` ([Peripherals.h](../src/itruss/arduino/Peripherals.h)) adapts any LCD class with `setCursor(column, row)` and `write(byte)`, for example `LiquidCrystal` or `LiquidCrystal_I2C`.

| Member | Does |
|---|---|
| `explicit StatusDisplay(CharDisplay& display, uint8_t columns = 16)` | 16 or 20 columns (at most `kMaxColumns`, 20) |
| `void update(const Structure& structure, uint32_t nowMs)` | redraws if due; never blocks |
| `void setRefreshMs(uint16_t refreshMs)` | minimum time between refreshes (default 200 ms) |
| `void setUnit(char first, char second)` | two-character force unit after the number (default `lb`) |

```cpp
#include <LiquidCrystal.h>

LiquidCrystal lcd(2, 3, 4, 5, 6, 7);
LcdDisplay<LiquidCrystal> lcdPort(lcd);
StatusDisplay statusDisplay(lcdPort, 16);
// setup():
lcd.begin(16, 2);
// loop():
statusDisplay.update(sculpture.structure(), millis());
```

### Serial console

`Console` ([Console.h](../src/itruss/app/Console.h)) is the command line for calibrating and tuning without re-flashing, and the source of the JSON telemetry stream. With the serial driver it brings in, it needs 12 to 13 KB of flash (on a Mega, ClassicTriangle is 39496 B with it and 26910 B without; TwoCellTriangle, whose stored settings go with the console, 46342 B and 32920 B), so ClassicTriangle and TwoCellTriangle build it in only where `ITRUSS_BOARD_BIG` is 1; the Calibration example always includes it. The commands are listed in [SERIAL_CONSOLE.md](SERIAL_CONSOLE.md).

Fill a `ConsoleTargets` with whatever the console may talk to. Its constructor sets every pointer to `nullptr`, and any of them may stay so: a command whose object is missing changes nothing. `tare`, `cal` and `scale` then answer "no load cells attached", `demo` "no demo player", and `save`, `load` and `wipe` "this sketch keeps no settings". The Calibration example sets only `cells` and `settings`.

| Field | Type |
|---|---|
| `structure` | `Structure*` |
| `lights` | `LightEngine*` |
| `sound` | `SoundEngine*` |
| `cells` | `LoadCellArrayBase*` |
| `demo` | `DemoPlayer*` |
| `settings` | `Settings*` |

| Member | Does |
|---|---|
| `Console(TextPort& port, const ConsoleTargets& targets)` | `port` is usually `StreamPort serialPort(Serial)` |
| `void begin()` | prints the banner (version, member and sensor count, and the `begin()` result in words) and registers as an event listener. Call after `sculpture.begin()`. Without a `structure` target the banner has only the version, and nothing is registered |
| `void update(uint32_t nowMs)` | reads up to 32 bytes of input, runs completed lines, sends telemetry; the telemetry never waits for the port (below) |
| `void setStreamMs(uint16_t periodMs)`, `uint16_t streamMs() const` | telemetry period; 0 = off (the default). A period below 20 ms is raised to 20 ms. Needs a `structure` target |
| `void setWatch(bool on)` | print the load-cell readings a few times a second (every 400 ms). Needs a `cells` target |
| `void execute(const char* line, uint32_t nowMs)` | run one command line as if typed |
| `void finishTelemetry()` | finish a telemetry line that is half sent, waiting for the port if it has to. Call it before the sketch prints anything of its own to the console's port, so that nothing lands in the middle of a line (Legacy2021Hardware does) |
| `void onEvent(const Event& event, uint32_t nowMs)` | the `EventListener` part: while the stream is on, every event goes out as a line of its own |

Telemetry never waits for the serial port. A line goes out a piece at a time while the port's send buffer has room, which the console learns from [`TextPort::writeRoom()`](#writing-your-own-sink-or-adapter); `StreamPort` asks `Stream::availableForWrite()`. A stream that cannot tell (one that has never reported room for 32 bytes, such as `SoftwareSerial`) gets each line in one go. A new line starts only when the last one has gone, so the real rate is limited by the port: a line of the 23-member bridge is about 300 bytes, about 26 ms at 115200 baud. Every piece of a line, its opening included, is at most 18 bytes, and a piece is started only when the port has room for 20. Replies to commands, event lines and `watch` lines are written at once and may wait for the port. One that comes while a telemetry line is half sent first finishes that line, which may wait too, so each telemetry line stays one whole JSON object. A sketch that prints to the same port itself calls `finishTelemetry()` first. Time stamps (`"t"`) are unsigned milliseconds and wrap after 49.7 days; a value that is not a finite number is sent as `null`. The line formats are in [SERIAL_CONSOLE.md](SERIAL_CONSOLE.md#the-telemetry-stream).

```cpp
StreamPort serialPort(Serial);
ConsoleTargets consoleTargets() {
  ConsoleTargets t;
  t.structure = &sculpture.structure();
  t.lights = &sculpture.lights();
  t.sound = &sculpture.sound();
  t.cells = &cells;
  return t;
}
Console console(serialPort, consoleTargets());

void setup() {
  Serial.begin(115200);
  // ... describe, attach, map ...
  sculpture.begin(millis());
  console.begin();
}

void loop() {
  const uint32_t now = millis();
  sculpture.update(now);
  console.update(now);
}
```

Member and cell numbers on the console are 1-based (M1 is member 0), and numbers that count something must be whole: `break 1.5` is rejected.

### Push button

`PushButton` ([ArduinoHal.h](../src/itruss/arduino/ArduinoHal.h)) is a debounced button with short and long presses, used by the examples for tare, palette and heal.

```cpp
explicit PushButton(uint8_t pin, bool activeLow = true, uint16_t longPressMs = 1200);
```

`begin()` sets the pin mode (internal pull-up when `activeLow`). `update(nowMs)` returns `PushButton::kShort` on release, `PushButton::kLong` once while held past `longPressMs`, otherwise `PushButton::kNone`.

## Events

The structure tells listeners what happens. The light and sound engines are listeners themselves; your own code can be one too.

### `EventType`

| Value | Raised when | `index` | `value` |
|---|---|---|---|
| `kEventBoot` | `begin()` / `beginDirect()` succeeded | 0 | 0 |
| `kEventTouch` | load appeared after a rest | 0 | 0 |
| `kEventRest` | back to rest after `restTimeoutMs` of quiet | 0 | 0 |
| `kEventWarning` | a member leaves `kMemberOk` (warning or critical) | member | 0 |
| `kEventSnap` | a member snaps, by itself or through `snapMember()` | member | `FailureMode`: `kFailRupture` (0) or `kFailBuckle` (1) |
| `kEventCollapse` | the structure collapses | the member whose snap brought it down | 0 |
| `kEventHealStart` | healing begins | 0 | 1 if healing from a collapse, else 0 |
| `kEventHealed` | the heal phase is over | 0 | 0 |
| `kEventFault` | model mode: the remaining sensors can no longer resolve the loads | 0 | 0 |
| `kEventFaultCleared` | model mode: they can again | 0 | 0 |
| `kEventSensorLost` | a sensor stopped delivering valid data | sensor | 0 |
| `kEventSensorBack` | it recovered | sensor | 0 |
| `kEventAlarm` | the hardware-protection alarm went on: a load cell is near its real, physical rating, or the sketch called `setAlarm(true)` | 0 | 0 |
| `kEventAlarmCleared` | the alarm is over | 0 | 0 |
| `kEventTare` | a `tareAll()` finished, or a cell that was out at power-up got its first tare when it turned up (needs `cells.reportTo()`) | 0, or that cell | 0 |
| `kEventCalibrated` | `cells.calibrate()` succeeded (needs `cells.reportTo()`) | cell | 0 |

An `Event` has three `uint8_t` fields: `type` (an `EventType`), `index` and `value`, as above. Member and sensor indices are 0-based.

### Listening

```cpp
class EventListener {
 public:
  virtual void onEvent(const Event& event, uint32_t nowMs) = 0;
};
```

Register with `sculpture.structure().addListener(&listener)`. It returns `true` if the listener was added or is already registered, `false` when the table is full. There are 4 slots: a `Sculpture` takes 2 (its light and sound engines) and `Console::begin()` takes 1, so a sketch with the console has one left.

`onEvent()` runs inside the call that caused the event. That is usually `sculpture.update()`, but `snapMember()` and `heal()` raise theirs at once, a tare event comes from inside `cells.poll()` (which `sculpture.update()` calls) and a calibration event from inside `cells.calibrate()`. Keep it short and never block in it. `structure().raise(type, index, value, nowMs)` sends an event of your own to every listener.

A listener that raises a pin for 250 ms on every snap, for a relay, a solenoid driver or another board:

```cpp
class SnapOutput : public EventListener {
 public:
  explicit SnapOutput(uint8_t pin) : pin_(pin), offAt_(0), on_(false) {}

  void begin() {
    pinMode(pin_, OUTPUT);
    digitalWrite(pin_, LOW);
  }

  void onEvent(const Event& event, uint32_t nowMs) {
    if (event.type != kEventSnap) return;
    digitalWrite(pin_, HIGH);
    offAt_ = nowMs + 250;
    on_ = true;
  }

  void update(uint32_t nowMs) {
    if (on_ && (int32_t)(nowMs - offAt_) >= 0) {
      digitalWrite(pin_, LOW);
      on_ = false;
    }
  }

 private:
  uint8_t pin_;
  uint32_t offAt_;
  bool on_;
};

SnapOutput snapOutput(8);

// setup(), after the sculpture has been set up:
//   snapOutput.begin();
//   sculpture.structure().addListener(&snapOutput);
// loop():
//   snapOutput.update(now);
```

> [!WARNING]
> A microcontroller pin cannot drive a relay coil, solenoid or motor directly. Switch those through a transistor or driver module with a flyback diode, and power them from their own supply.

## Reading state and driving it

`sculpture.structure()` returns the `Structure` ([Structure.h](../src/itruss/core/Structure.h)), which holds the live state.

### The whole structure

| Function | Returns |
|---|---|
| `StructureState state() const` | `kStateRest`, `kStateActive`, `kStateCollapsed`, `kStateHealing` or `kStateFault` |
| `uint32_t stateSince() const` | time (ms) the state last changed |
| `uint32_t collapseSince() const` | time (ms) of the last collapse; unlike `stateSince()`, not moved when a sensor fault comes and goes over the wreck, so the collapse is not shown twice |
| `uint8_t memberCount() const` | members in use |
| `uint8_t sensorCount() const` | sensors in use |
| `uint8_t loadCount() const` | load points (0 in direct mode) |
| `float load(uint8_t k) const`, `const float* loads() const` | current load at load point `k` (model mode), estimated or injected |
| `uint8_t brokenCount() const` | members snapped right now |
| `bool broken(uint8_t m) const` | member `m` is snapped |
| `float peakUtilization() const` | highest utilization among the intact members |
| `float inputLevel() const` | largest load (model mode) or sensor reading (direct mode) right now |
| `float quietForce() const` | the hands-off threshold in use |
| `uint8_t collapseOrigin() const` | the member whose snap caused the collapse, or `kNone` |
| `uint16_t snapCount() const` | snaps since `begin()` |
| `float capacity(uint8_t member, bool tension) const` | a member's limit; `kNoLimit` if it has none |
| `float sensorValue(uint8_t i) const`, `bool sensorValid(uint8_t i) const` | the latest reading of a sensor, and whether it is valid |
| `const SensorDef& sensor(uint8_t i) const` | `kind` (`kSensorMember` / `kSensorLoad`) and `index` of a sensor |
| `bool alarm() const` | the hardware-protection alarm is on: `setAlarm()` or `setSensorAlarm()` was set at the last update |
| `bool directMode() const`, `ConfigError error() const` | mode, and the last `begin()` result |
| `const TrussSolver& solver() const` | the solver; `solver().influence(member, load)` is the force in a member per unit load at a load point |
| `bool displacements(float* outXY) const` | joint displacements (x0, y0, x1, ...) under the current loads; model mode with `Displacements = true` only |

| `StructureState` | Meaning |
|---|---|
| `kStateRest` | nobody is touching it; the light engine plays its attract mode |
| `kStateActive` | under load |
| `kStateCollapsed` | too many members gone |
| `kStateHealing` | coming back |
| `kStateFault` | the sensors cannot determine the loads (model mode) |

### One member: `MemberState`

`structure().member(m)` returns a `const MemberState&`:

| Field | Type | Meaning |
|---|---|---|
| `force` | `float` | smoothed axial force, positive = tension |
| `utilization` | `float` | \|force\| / capacity; 1.0 = at the limit; 0 while snapped |
| `phaseSince` | `uint32_t` | time (ms) the phase last changed |
| `overMs` | `uint16_t` | how long the member has been above its limit |
| `phase` | `uint8_t` | `MemberPhase`: `kMemberOk`, `kMemberWarning`, `kMemberCritical`, `kMemberSnapped`, `kMemberHealing` |
| `failure` | `uint8_t` | `FailureMode` of the most recent snap: `kFailRupture` (tension) or `kFailBuckle` (compression) |
| `breakAt` | `uint8_t` | where along its length it broke, 0 to 255 |
| `place` | `uint8_t` | horizontal position of the member in the structure, 0 to 255 (used for travelling effects and sound panning) |
| `faulted` | `uint8_t` | direct mode: non-zero while this member's sensor is not delivering data |

```cpp
const MemberState& tie = sculpture.structure().member(0);
if (tie.phase == kMemberCritical && tie.force > 0.0f) {
  // the bottom tie is close to rupturing
}
```

### Commands

| Function | Does |
|---|---|
| `void heal(uint32_t nowMs)` | mend everything now (if anything is broken or the structure has collapsed). During a sensor fault the members are mended without the heal show, and the structure stays in `kStateFault` until the sensors are back |
| `bool snapMember(uint8_t member, uint8_t failure, uint32_t nowMs)` | break a member on purpose; `failure` is `kFailBuckle`, anything else counts as a rupture. `false` before `begin()`, for an invalid or already snapped member, or while collapsed, healing or in a sensor fault |
| `void setAlarm(bool active)` | the sketch's own input to the hardware-protection alarm: a limit switch, a tilt sensor, a supervisor's button |
| `void setSensorAlarm(bool active)` | the sensor layer's input: `Sculpture::update()` sets it from the array's `overloaded()` on every pass, also while loads are injected |
| `void setSensor(uint8_t sensor, float force, bool valid = true)` | the latest reading of a sensor; `Sculpture::update()` calls it for you. `valid = false`, or a value that is not a finite number, marks the sensor as faulted; a change of validity raises `kEventSensorLost` or `kEventSensorBack` at once |
| `void capacitiesChanged()` | call after changing capacities through `truss()` after `begin()`: works out the automatic quiet force again. `setDirectCapacity()` does it itself |

The alarm is on while either input is set, and `alarm()`, `kEventAlarm` and `kEventAlarmCleared` follow at the next update; the two inputs do not overwrite each other. A member broken with `snapMember()` (or the console's `break`) on a sculpture that nobody is touching wakes it: the structure goes to `kStateActive` without a touch event and, with `autoHeal`, heals `healDelayMs` after the break.

### Injecting loads and the demo player

For demos, the simulator and tests the sensors can be overridden:

| Function | Mode | Does |
|---|---|---|
| `void injectLoads(const float* loads)` | model | uses `loads[0 .. loadCount() - 1]` instead of the estimate; ignored in direct mode |
| `void injectMemberForces(const float* forces)` | direct | uses `forces[0 .. memberCount() - 1]` as the member readings; ignored in model mode |
| `void clearInjection()` | both | back to the sensors |
| `bool injected() const` | both | injection is active |

The injected values stay until replaced or cleared; a value that is not a finite number is taken as zero. While injecting, `Sculpture::update()` still services the sensors but does not pass their readings on, so a sensor fault during a demo shows when the demo ends. The overload alarm is the exception: it follows the cells all the time, so a visitor who overloads the sculpture during a demo still sets it off.

```cpp
float loads[2] = {15.0f, 0.0f};                 // 15 lb straight down on the apex
sculpture.structure().injectLoads(loads);
```

`Demo<Channels>` ([DemoPlayer.h](../src/itruss/core/DemoPlayer.h)) is a scripted performance built on injection: it pushes each load point (or, in direct mode, each member) in turn to a fraction of the load at which the first member would reach its capacity, and every few steps overloads it so the snap, collapse and heal are shown too. `Channels` is the number of load points (model mode) or members (direct mode). `Demo<Channels>` is `DemoPlayer` with its scratch array included.

| Member | Default | Meaning |
|---|---|---|
| `void start(Structure& structure, uint32_t nowMs)` | | heals the structure and starts the script |
| `void stop(Structure& structure)` | | stops and clears the injection |
| `bool running() const` | | |
| `void update(Structure& structure, uint32_t nowMs)` | | call every `loop()`, before `sculpture.update()` |
| `uint16_t rampMs` | 2600 | time to push up to the target |
| `uint16_t holdMs` | 1400 | time held at the target |
| `uint16_t releaseMs` | 1300 | time to let go |
| `uint16_t pauseMs` | 900 | rest between steps |
| `bool allowOverload` | `true` | include the steps that break the structure |

```cpp
Demo<kMembers> demo;

void setup() {
  // ... as in Minimal, without the load cells ...
  sculpture.begin(millis());
  demo.start(sculpture.structure(), millis());
}

void loop() {
  const uint32_t now = millis();
  demo.update(sculpture.structure(), now);  // imaginary hands
  sculpture.update(now);
}
```

[SimulatedDemo](../examples/SimulatedDemo/SimulatedDemo.ino) is the full sketch. With a `Console` whose `demo` target is set, the demo can also be started and stopped from the serial line.

## Persistence

`Settings` ([Settings.h](../src/itruss/app/Settings.h)) keeps calibration and preferences across power cycles in a record with a version byte and a CRC-16, so a blank, foreign or half-written EEPROM is ignored rather than loaded. Bytes are only rewritten when they change.

A record is made of parts, and it remembers which of them it holds. Each part belongs to one of the targets below:

| Part | Target | Stored |
|---|---|---|
| calibration | `cells` | each load cell's scale and zero |
| lights | `lights` | the palette id, `brightness`, `maxMilliamps`, `flow`, `attract` |
| sound | `sound` | the `enabled` switch, `creakDensity` |
| behaviour | `structure` | `snapEnabled` |

Not stored: member capacities, the truss, the rest of `Behavior`, the colours of a custom palette (a record saved while one is in use leaves the palette alone when it is loaded).

A sketch writes only the parts it has a target for; the other parts of the stored record are kept as they are, and a sketch without load cells keeps the stored calibration. So the Calibration example, which has only load cells, saves the calibration without touching the palette or LED budget that the sculpture's own sketch saved. A sketch that has load cells writes their current scale and zero with every save. Loading applies only the parts that the record holds and the sketch has a target for, and `load()` says whether there was any: the Calibration example, which passes only its cells, prints "Stored calibration loaded." only when calibration was loaded.

| Member | Does |
|---|---|
| `explicit Settings(Storage& storage, uint16_t baseAddress = 0)` | the record occupies `size(cellCount)` bytes from `baseAddress` |
| `bool load(const SettingsTargets& targets)` | applies every part the record holds for which `targets` has an object, and returns `true` only if it applied something. Applies nothing and returns `false` if there is no record, if it fails its checks, or if it holds calibration for a different number of cells than `targets.cells` has. It also returns `false` when the record holds none of the parts `targets` asks for: a record of lights, sound and behaviour, loaded by a sketch that passes only `cells` |
| `bool save(const SettingsTargets& targets)` | writes the parts for which `targets` has an object, commits, then reads the record back: `true` if the medium accepted the commit and the record is intact. `false` if `Storage::commit()` reports a failure, on a board without EEPROM (SAMD: Zero, MKR, Nano 33 IoT; mbed: Nano 33 BLE, the Arduino-mbed Pico core), on failing memory, or if `targets.cells` has more than `kMaxCells` cells (then nothing is written) |
| `bool erase()` | invalidates the stored record: `true` if the medium took the change and no valid record is left, `false` on a board without EEPROM or if `Storage::commit()` reports a failure |
| `static uint16_t size(uint8_t cellCount)` | 12 + 8 × `cellCount` + 2 bytes |
| `kHeaderSize`, `kVersion`, `kMaxCells` | 12, 2 and 30. `size(30)` is 254 bytes, inside the 256 that `BoardStorage` reserves by default. A record that claims more than 30 cells counts as damaged |

The record, byte by byte ([Settings.cpp](../src/itruss/app/Settings.cpp)). Multi-byte values are stored the way the board holds them in memory; a record is only ever read back by the board that wrote it.

| Bytes | Content |
|---|---|
| 0, 1 | magic `iT` |
| 2 | version (2) |
| 3 | number of load cells; 0 = no calibration stored |
| 4 | parts held: bit 0 lights, bit 1 sound, bit 2 behaviour |
| 5 | palette id; 0xFF = a custom palette was in use, leave the palette alone |
| 6 | brightness |
| 7, 8 | LED current budget in mA, low byte first |
| 9 | flags: bit 0 snap, bit 1 sound, bit 2 flow, bit 3 attract |
| 10 | creak density |
| 11 | reserved (0) |
| 12 on | 8 bytes per cell: `float` counts per unit, `int32_t` zero |
| last 2 | CRC-16/CCITT of everything before, low byte first |

A record written by the first development build of version 3 (record version 1) is ignored: calibrate again.

There is one copy of the record. A reset or power cut during the fraction of a second that a save takes can leave it damaged; `load()` then returns `false` and the sketch starts with its built-in defaults. Note the numbers that `status` prints after calibrating, so that you can put them back.

`SettingsTargets` names what is saved and restored; any pointer may be `nullptr` (that part is then neither written nor applied), and unlike `ConsoleTargets` it has no constructor, so set all four:

| Field | Type |
|---|---|
| `structure` | `Structure*` |
| `lights` | `LightEngine*` |
| `sound` | `SoundEngine*` |
| `cells` | `LoadCellArrayBase*` |

`BoardStorage` ([Peripherals.h](../src/itruss/arduino/Peripherals.h)) is the `Storage` for the board's EEPROM, or its flash emulation on ESP32, ESP8266, RP2040 and STM32. Call `begin(uint16_t size = 256)` in `setup()`. On ESP32, ESP8266 and RP2040 it reserves that many bytes of emulated EEPROM, which must hold `Settings::size()` bytes from the base address; the default holds a record of `kMaxCells` cells from address 0. On STM32 the size is not used. On those four cores the bytes are collected in RAM and written to flash in one go by `commit()`, which `save()` calls at the end. What `commit()` does, and so what the read-back that follows it can see:

| Core | `commit()` |
|---|---|
| ESP32, ESP8266, RP2040 (Earle Philhower core) | returns the result of `EEPROM.commit()`. These cores keep the bytes in RAM, where they would read back intact even if the flash refused them: only `commit()` can tell |
| STM32 | writes the buffer with the core's buffered EEPROM calls (one sector erase per save, not one per byte), then fills the buffer again from flash, so the read-back reads the flash; returns `true` |
| AVR, megaAVR, Renesas, Teensy | returns `true`: writes go straight to the EEPROM, and the read-back reads it |
| SAMD, mbed (no EEPROM library) | returns `false`. `BoardStorage` is a placeholder that keeps nothing, and `BoardStorage::persistent()` returns `false` |

On every board, then, `save()` returns `false` when the medium says it did not keep the bytes or when they do not read back. Define `ITRUSS_HAS_EEPROM` before the include to override the detection.

```cpp
BoardStorage storage;
Settings settings(storage);

SettingsTargets settingsTargets() {
  SettingsTargets t;
  t.structure = &sculpture.structure();
  t.lights = &sculpture.lights();
  t.sound = &sculpture.sound();
  t.cells = &cells;
  return t;
}

void setup() {
  storage.begin();
  // ... cells.setCalibrationAll(...) and the rest: the defaults ...
  settings.load(settingsTargets());   // stored values, if any, replace the defaults
  sculpture.begin(millis());
  cells.tareAll();
}
```

`settings.save(settingsTargets())` stores the current values and returns whether the medium took them and they read back intact. The console's `save` command does the same when its `settings` target is set, and answers "saved" or "NOT saved: no working storage on this board"; `load` answers "loaded" if it applied anything, otherwise "nothing valid stored" ([SERIAL_CONSOLE.md](SERIAL_CONSOLE.md), [CALIBRATION.md](CALIBRATION.md)).

## Memory and limits

### Static sizing

There is no heap. The template arguments of `Sculpture<Joints, Members, Loads, Sensors, Displacements>` are upper bounds and size every array at compile time, so the "global variables" figure in the build report is all the RAM the sculpture will use. Sizes that grow quickly with the arguments:

| Storage | Size (floats) |
|---|---|
| stiffness factor | f(f + 1) / 2, with f = 2 × `Joints` - 3 |
| member influence matrix | `Members` × `Loads` |
| joint influence matrix (only with `Displacements = true`) | 2 × `Joints` × `Loads` |
| estimator gain | `Loads` × `Sensors` |

Pick the smallest numbers that hold your truss. Leave `Displacements` at `false`: only the simulator draws displacements, and a sculpture has no use for them. `DirectSculpture<Members>` needs no solver storage worth mentioning, and a sketch that only calls `beginDirect()` lets the linker drop the solver entirely.

Measured with avr-gcc 7.3.0 and the AVR core's own flags (`-Os -flto`, as the Arduino IDE builds); the IDE's own toolchain may differ by a few hundred bytes. [BOARDS.md](BOARDS.md) has the full tables.

| Sketch | Board | Flash | Static RAM |
|---|---|---|---|
| Minimal (direct, 3 members) | Uno | 24500 B (75 %) | 1025 B |
| ClassicTriangle (direct, 3 members) | Uno | 25940 B (80 %) | 1056 B |
| TwoCellTriangle (`Sculpture<3, 3, 2, 2>`) | Uno | 31434 B (97 %) | 1029 B |
| SimulatedDemo (`Sculpture<12, 23, 5, 5>`) | Mega 2560 | 31318 B (12 %) | 3430 B |
| PrattBridge (`Sculpture<12, 23, 5, 5>`) | Mega 2560 | 48824 B (19 %) | 4281 of 8192 B |

The flash available to a sketch is 32256 B on an Uno, 30720 B on a Nano (what its bootloader leaves), 28672 B on a Leonardo or Micro and 253952 B on a Mega 2560. TwoCellTriangle therefore fits an Uno but not a Nano or a Leonardo. The 23-member bridge needs more than the 2 KB of RAM of an Uno; `ITRUSS_BOARD_BIG` is 1 on boards that have it.

### What `begin()` returns

`begin()` and `beginDirect()` return a `ConfigError`; `structure().error()` returns the last one. Until a `begin()` succeeds, `Structure::update()` does nothing, so no forces are shown and the state never changes. Events from outside the state machine still come: `setSensor()` raises `kEventSensorLost` and `kEventSensorBack` when a sensor changes validity, and the load cells raise `kEventTare` and `kEventCalibrated` through `raise()`. `Console::begin()` prints the result in words.

| `ConfigError` | Meaning | Console prints | Fix |
|---|---|---|---|
| `kConfigOk` | ready | ok | |
| `kConfigNotStarted` | `begin()` has not been called | begin() has not been called | |
| `kConfigEmpty` | nothing to solve: no members (also after a preset that rejected its arguments), or no joint is free to move | nothing to solve: no members, or no free joint | describe the truss before `begin()`; check the preset's arguments and the supports |
| `kConfigUnstable` | the truss is a mechanism: fewer than 3 restraints, or members too few or in the wrong places to hold it still. Also a large sound truss that 32-bit floats take for one because its member rigidities are far apart: over the cases of the solver tests, intact 30-panel presets from 300 : 1, and 24-panel ones at 1000 : 1 | truss is a mechanism: check supports and bracing | check supports and bracing; `truss().indeterminacy()` must not be negative; keep the rigidities given to `addMember()` within 100 : 1 |
| `kConfigUnobservable` | the sensors cannot resolve the load points | sensors cannot resolve the load points | add or move sensors |
| `kConfigNoMemory` | storage too small for this truss: a joint, member or load point did not fit (`truss().overflowed()`, also after a preset that found the storage too small), the solver or estimator has too little workspace, the truss has more than 120 joints, or in direct mode there are more members than the `Members` or `Sensors` size | Sculpture<> sizes too small for this truss | raise the `Sculpture<>` sizes |
| `kConfigBadSensor` | a sensor names a member or load point that does not exist | a sensor names a member or load point that does not exist | check the indices passed to `addMemberSensor()` / `addLoadSensor()` |

```cpp
const ConfigError error = sculpture.begin(millis());
if (error != kConfigOk) {
  Serial.print(F("begin() failed: "));
  Serial.println((int)error);
}
```

### Counts and indices

| Limit | Value | Source |
|---|---|---|
| Joints, members, load points, sensors | `uint8_t` each; index `kNone` (0xFF) means "none" | [Platform.h](../src/itruss/core/Platform.h) |
| Joints the solver accepts | 120 (more gives `kConfigNoMemory`) | [TrussSolver.cpp](../src/itruss/core/TrussSolver.cpp) |
| Preset panels | `warren` 2 to 60; `pratt` / `howe` even, 4 to 60 | [Presets.cpp](../src/itruss/core/Presets.cpp) |
| Event listeners | 4 per structure (2 taken by `Sculpture`, 1 by `Console`) | [Structure.h](../src/itruss/core/Structure.h) |
| LCD columns | 20 (`StatusDisplay::kMaxColumns`) | [StatusDisplay.h](../src/itruss/app/StatusDisplay.h) |
| Console line | 39 characters | [Console.h](../src/itruss/app/Console.h) |
| Telemetry period | 20 ms at the shortest, and no shorter than the port needs to send a line | [Console.h](../src/itruss/app/Console.h) |
| Load cells in a settings record | 30 (`Settings::kMaxCells`) | [Settings.h](../src/itruss/app/Settings.h) |
| Default board pins for HX711 data | 6 entries in `ITRUSS_PIN_HX_DATA` on most boards, 5 on the ESP32-C3, 3 on the ESP8266 (`ITRUSS_DEFAULT_HX_MAX`) | [BoardProfile.h](../src/itruss/boards/BoardProfile.h) |
| Force without a limit | `kNoLimit` (1.0e30) | [Platform.h](../src/itruss/core/Platform.h) |

The version is available as `ITRUSS_VERSION_STRING` (`"3.0.0"`) and `ITRUSS_VERSION_MAJOR`, `ITRUSS_VERSION_MINOR`, `ITRUSS_VERSION_PATCH`.

## Pins and build options

### The board profile

[BoardProfile.h](../src/itruss/boards/BoardProfile.h) gives each board family its default wiring. Each family sets `ITRUSS_DEFAULT_*` values, and the names a sketch reads are derived from them at the end of the file. Define any of these names before `#include <InteractiveTruss.h>` and your value is used instead. Nothing in the library reads them; the examples do. [BOARDS.md](BOARDS.md) lists the values per board.

| Macro | Meaning |
|---|---|
| `ITRUSS_PIN_PIXELS` | data pin of the LED strip |
| `ITRUSS_PIN_BUZZER` | buzzer; on the classic AVR boards Timer 1's output pin (9; 11 on a Mega), see [`Buzzer<Pin>`](#audio-sinks) |
| `ITRUSS_PIN_BUTTON` | push button |
| `ITRUSS_PIN_HX_CLOCK` | the HX711 clock pin all amplifiers share |
| `ITRUSS_PIN_HX_DATA` | the pins that can take an amplifier's data line, as an initialiser list: `const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;` |
| `ITRUSS_PIN_DF_TX`, `ITRUSS_PIN_DF_RX` | ESP32 family only: the pins to open `Serial1` on for a DFPlayer (ESP32 4 and 35, ESP32-S3 13 and 12, ESP32-C3 2 and 8). The driver only sends |
| `ITRUSS_BOARD_BIG` | 1 on boards with room for the serial console and the 23-member bridge; 0 on the 32 KB AVR boards (Uno, Nano, Leonardo, Micro) |
| `ITRUSS_LOGIC_3V3` | 1 if the board's logic runs at 3.3 V; for your own use |
| `ITRUSS_BOARD_NAME` | the family's name as a string, such as `"Mega 2560"`; SelfTest prints it. Not meant to be overridden |

```cpp
#define ITRUSS_PIN_PIXELS 5
#define ITRUSS_PIN_HX_DATA {8, 10, 11}
#define ITRUSS_BOARD_BIG 0
#include <InteractiveTruss.h>
```

`ITRUSS_REQUIRE_HX_PINS(pins, cells)` goes after the pin list in a sketch. It is a `static_assert` that stops the build with a readable message when the array `pins` has fewer entries than `cells`, for example five cells on an ESP8266, whose profile has three data pins. Every example that takes its load-cell pins from the profile uses it.

```cpp
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;
ITRUSS_REQUIRE_HX_PINS(kHxData, kCells);
```

### Build options

| Macro | Default | Effect |
|---|---|---|
| `ITRUSS_BUZZER_USE_TONE` | not defined | `Buzzer<Pin>` uses `tone()` even on Timer 1's pin. Define it before the include |
| `ITRUSS_FIX_MILLIS` | 1 on an ATmega2560 or 1280 with the AVR core (Mega), not defined elsewhere | `NeoPixelSink::show()` adds the time the strip cost `millis()` back to the core's `timer0_millis` ([Pixel sinks](#pixel-sinks)). Define it as 0 before the include to switch that off. It works only with the AVR core |
| `ITRUSS_SOLVER_PIVOTING` | 0 on AVR boards with less than 4 KB of RAM (`RAMEND < 0x1000`: Uno, Nano, Leonardo, Micro), 1 elsewhere | 1: the stiffness matrix is factorised with pivoting, and the threshold for "singular" grows with the size of the truss. 0: plain factorisation with a fixed threshold, which leaves TwoCellTriangle 520 bytes smaller on an Uno; it gives the right verdict on every case of the solver tests up to eight panels, far more truss than fits in 2 KB of RAM ([ARCHITECTURE.md](ARCHITECTURE.md#telling-a-mechanism-from-a-structure)). It is read where the solver is compiled, so a `#define` in the sketch does not reach it: set it for the whole build, for example with `--build-property "compiler.cpp.extra_flags=-DITRUSS_SOLVER_PIVOTING=1"` in arduino-cli or `build_flags` in PlatformIO |
| `ITRUSS_HAS_EEPROM` | detected from the core ([Persistence](#persistence)) | 0: `BoardStorage` keeps nothing. Define it before the include to override the detection |

## Writing your own sink or adapter

Every piece of hardware sits behind a small interface. Implement the pure virtual functions below and hand the object to the library. The interfaces have protected, non-virtual destructors, so an object cannot be deleted through the interface pointer. Worked examples are in [ARCHITECTURE.md](ARCHITECTURE.md).

**`PixelSink`** ([LightEngine.h](../src/itruss/core/LightEngine.h)): anything that shows pixels. Pass to `attachPixels()`.

```cpp
virtual uint16_t pixelCount() const = 0;
virtual void setPixel(uint16_t index, uint8_t r, uint8_t g, uint8_t b) = 0;
virtual void clear() = 0;                    // set every pixel to black
virtual void scaleAll(uint8_t scale) = 0;    // multiply every pixel by scale / 256 (power limiter)
virtual void show() = 0;                     // push the frame to the LEDs
```

**`AudioSink`** ([SoundEngine.h](../src/itruss/core/SoundEngine.h)): anything that makes the sounds. Pass to `attachAudio()`.

```cpp
virtual void play(uint8_t sound, uint8_t intensity, uint8_t place) = 0;  // SoundId, 0..255, 0..255
virtual void update(uint32_t nowMs) = 0;                                 // called regularly
```

`place` is where along the sculpture the sound happens, for stereo panning.

**`SensorArray`** ([SensorArray.h](../src/itruss/core/SensorArray.h)): any set of force sensors. Pass to `attachSensors()`.

```cpp
virtual uint8_t count() const = 0;
virtual void poll(uint32_t nowMs) = 0;                     // service the hardware; return quickly
virtual bool read(uint8_t index, float& force) const = 0;  // false if not delivering data
virtual bool overloaded() const = 0;                       // any sensor near its physical rating
```

**`Hal`** ([Hal.h](../src/itruss/drivers/Hal.h)): the board services the HX711 driver uses. `ArduinoHal` implements it with the Arduino API; on the ESP32 its critical section is a FreeRTOS one (`portENTER_CRITICAL`), because `noInterrupts()` did nothing there before version 2 of the core.

```cpp
virtual void pinOutput(uint8_t pin) = 0;
virtual void pinInput(uint8_t pin, bool pullUp) = 0;
virtual void pinWrite(uint8_t pin, bool high) = 0;
virtual bool pinRead(uint8_t pin) = 0;
virtual void delayMicros(uint16_t microseconds) = 0;
virtual void enterCritical() = 0;   // begin a section that must not be interrupted
virtual void exitCritical() = 0;
```

**`ToneOutput`** ([Hal.h](../src/itruss/drivers/Hal.h)): a tone source for `ToneSequencer`. `TonePin` implements it with `tone()`, and `FixedTonePin<Pin>` with Timer 1 where it can and `tone()` elsewhere ([Audio sinks](#audio-sinks)).

```cpp
virtual void toneOn(uint16_t hertz) = 0;
virtual void toneOff() = 0;
```

**`ByteSink`** ([Hal.h](../src/itruss/drivers/Hal.h)): somewhere to send bytes, used by `DfPlayer`. `StreamPort` implements it.

```cpp
virtual void writeBytes(const uint8_t* data, uint8_t length) = 0;
```

**`TextPort`** ([Text.h](../src/itruss/app/Text.h)): a byte-oriented text channel for `Console`. `StreamPort` implements it for any Arduino `Stream`.

```cpp
virtual int readByte() = 0;                 // next received byte, or -1 if nothing is waiting
virtual void writeByte(uint8_t value) = 0;  // may wait while the send buffer is full
virtual int writeRoom() { return -1; }      // bytes writeByte() takes now without waiting
```

`writeRoom()` is the one function with a default. Return how many bytes `writeByte()` would take right now without waiting, or -1 if the port cannot tell; -1 means writing costs no time, which is true of a PC and of a test. The console's telemetry stream goes by it so that it never waits for the port. `StreamPort::writeRoom()` returns `Stream::availableForWrite()`, or -1 for a stream that has never answered 32 or more there: the AVR `SoftwareSerial` always answers 0, and EspSoftwareSerial (the ESP8266's, and the usual one on the ESP32) and the Pico core's `Serial1` and `Serial2` answer 1 or 0. Such a port could never take a whole piece of a telemetry line, which would then never go out.

**`Storage`** ([Settings.h](../src/itruss/app/Settings.h)): non-volatile bytes for `Settings`. `BoardStorage` implements it.

```cpp
virtual uint8_t readByte(uint16_t address) = 0;
virtual void writeByte(uint16_t address, uint8_t value) = 0;
virtual bool commit() = 0;                  // flush where writes are buffered; false if refused
```

`commit()` returns `false` if the medium refused the write, and `true` otherwise, also where writes go straight to the medium. `save()` returns `false` as soon as `commit()` does; otherwise it believes only what it reads back. A back end that keeps the bytes in RAM until `commit()` must return the medium's real answer, because its RAM copy reads back intact either way ([ARCHITECTURE.md](ARCHITECTURE.md#a-new-storage-back-end-storage)).

**`CharDisplay`** ([StatusDisplay.h](../src/itruss/app/StatusDisplay.h)): a character display for `StatusDisplay`. `LcdDisplay<Lcd>` implements it.

```cpp
virtual void setCursor(uint8_t column, uint8_t row) = 0;
virtual void writeChar(char c) = 0;
```

**`EventListener`** ([Structure.h](../src/itruss/core/Structure.h)): see [Events](#events).

```cpp
virtual void onEvent(const Event& event, uint32_t nowMs) = 0;
```
