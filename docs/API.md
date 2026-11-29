# Library reference

Everything a sketch author calls, grouped by what you are trying to do. Every class and function lives in namespace `itruss` (the presets in `itruss::presets`; the `ITRUSS_*` macros are global) and comes in with the one header `#include <InteractiveTruss.h>`; the sketches in [examples/](../examples) show the calls in context.

How the pieces fit together is in [ARCHITECTURE.md](ARCHITECTURE.md), the maths behind model mode in [THEORY.md](THEORY.md), and what the lights and sounds mean in [BEHAVIOUR.md](BEHAVIOUR.md).

> [!NOTE]
> The library logic is covered by 127 host unit tests, and the examples are built with avr-gcc for Uno, Nano, Mega and Leonardo. Version 3 has not yet been run on a physical sculpture, and the non-AVR boards in the CI matrix should build but are not yet confirmed to (see [BOARDS.md](BOARDS.md)).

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
| `attachSensors(SensorArray*)` | where readings come from (usually a `LoadCellArray`) |
| `attachPixels(PixelSink*)` | where light goes |
| `attachAudio(AudioSink*)` | where sound goes |
| `addMemberSensor(member)`, `addLoadSensor(loadPoint)` | model mode: where each sensor sits ([Sensors](#sensors)) |
| `truss()` | the `TrussModel` to describe (model mode) |
| `behavior()`, `lights()`, `sound()`, `structure()` | the parts, for tuning and reading state |
| `begin(nowMs)` | check and solve; returns a [`ConfigError`](#what-begin-returns) |
| `beginDirect(memberCount, nowMs)` | direct mode on a plain `Sculpture<>` |
| `update(nowMs)` | call on every pass of `loop()`; never blocks |
| `setTickMs(tickMs)` | how often the structure is recomputed (default 10 ms); lights render on their own `LightConfig::frameMs` |

`update()` polls the sensor array, copies reading *i* to structure sensor *i* (unless loads are being [injected](#injecting-loads-and-the-demo-player)), passes the array's `overloaded()` to `setAlarm()`, steps the structure and the sound engine once per tick, and renders a light frame when one is due.

### Direct mode: one cell per member

This is [examples/Minimal](../examples/Minimal/Minimal.ino): three members, three HX711s on a shared clock, 12 LEDs per member.

```cpp
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>

using namespace itruss;

const uint8_t kMembers = 3;
const uint8_t kPixelsPerMember = 12;
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;

ArduinoHal hal;
LoadCellArray<kMembers> cells(hal, ITRUSS_PIN_HX_CLOCK, kHxData);
Adafruit_NeoPixel strip(kMembers * kPixelsPerMember, ITRUSS_PIN_PIXELS, NEO_GRB + NEO_KHZ800);
NeoPixelSink<Adafruit_NeoPixel> pixels(strip);
BuzzerAudio buzzer(ITRUSS_PIN_BUZZER);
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

The `ITRUSS_PIN_*` macros come from [BoardProfile.h](../src/itruss/boards/BoardProfile.h); [BOARDS.md](BOARDS.md) lists their values per board, and any pin numbers of your own work as well. On an Uno this sketch uses 23194 B of flash (71 %) and 979 B of static RAM.

### Model mode: a few cells, every member

This is [examples/TwoCellTriangle](../examples/TwoCellTriangle/TwoCellTriangle.ino) without its push button and serial console. Two cells, in the two rafters, are enough to work out the load on the apex and from it the force in all three members.

```cpp
#include <Adafruit_NeoPixel.h>
#include <InteractiveTruss.h>

using namespace itruss;

const uint8_t kCells = 2;
const uint8_t kPixelsPerMember = 12;
const uint8_t kHxData[] = ITRUSS_PIN_HX_DATA;

ArduinoHal hal;
LoadCellArray<kCells> cells(hal, ITRUSS_PIN_HX_CLOCK, kHxData);
Adafruit_NeoPixel strip(3 * kPixelsPerMember, ITRUSS_PIN_PIXELS, NEO_GRB + NEO_KHZ800);
NeoPixelSink<Adafruit_NeoPixel> pixels(strip);
BuzzerAudio buzzer(ITRUSS_PIN_BUZZER);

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

The full example, with its tare button, is 29800 B of flash (92 %) and 998 B of RAM on an Uno (where its console is left out, because `ITRUSS_BOARD_BIG` is 0), and does not fit a Leonardo (156 bytes over).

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
| `void clear()` | | removes every joint, member and load point |
| `uint8_t addJoint(float x, float y)` | index, or `kNone` if storage is full | new joints are free (`kFree`) |
| `uint8_t addMember(uint8_t a, uint8_t b, float rigidity = 1.0f)` | index, or `kNone` | `kNone` if storage is full, a joint index is invalid, `a == b`, or `rigidity` is not positive. `rigidity` is EA; only ratios matter. New members have no limit (`kNoLimit`) |
| `uint8_t addLoad(uint8_t joint, float dx, float dy)` | index, or `kNone` | the direction is normalised for you; a zero direction is rejected |
| `uint8_t addVerticalLoad(uint8_t joint)` | as `addLoad` | `addLoad(joint, 0.0f, -1.0f)`: a positive load pushes straight down |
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

Set capacities after adding the members: `setCapacityAll()` and `setCapacityBySlenderness()` only touch members that already exist. A member left at `kNoLimit` never snaps.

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

`itruss::presets::` ([Presets.h](../src/itruss/core/Presets.h), [Presets.cpp](../src/itruss/core/Presets.cpp)) fill a `TrussModel` with a ready-made geometry. Each one clears the model first, puts a pin on joint 0 (the left end) and a roller on the right-hand support, and returns `false` if a parameter is out of range or the storage is too small. On `false` the model is left empty, and `begin()` then returns `kConfigEmpty`; check the return value if you change the template sizes.

None of them sets capacities: call `setCapacityAll()` or `setCapacityBySlenderness()` afterwards.

| Function | Joints | Members | Load points | Requirements |
|---|---|---|---|---|
| `bool triangle(TrussModel& model, float base, float height, float apexAt = 0.5f)` | 3 | 3 | 2 (1 if the storage has room for only one) | `base > 0`, `height > 0`; storage for at least 3 joints, 3 members, 1 load |
| `bool equilateralTriangle(TrussModel& model, float side)` | 3 | 3 | 2 | `triangle(model, side, side * 0.8660254f, 0.5f)` |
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
       pin    roller             1 = sideways (+x) on the apex
```

| Joint | Position | Support |
|---|---|---|
| 0 | (0, 0) | pin |
| 1 | (`base`, 0) | roller |
| 2 | (`base * apexAt`, `height`) | free |

Load point 1 is added only if the model has room for a second load; `Sculpture<3, 3, 1, ...>` silently gets only load point 0.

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
| `void begin(uint32_t nowMs, uint8_t gain = 128)` | configures the pins. `gain` is 128 or 64 (input A) or 32 (input B) |
| `void setCalibrationAll(float countsPerUnit)` | the same scale for every cell; each cell keeps its own zero |
| `void setRatedCapacityAll(float rated)` | the cells' real physical rating, in force units; enables the overload alarm. 0 = unknown (the default: no alarm) |
| `void setZeroTrackingAll(float window, uint16_t holdMs = 4000)` | while a cell stays within `window` of zero for `holdMs`, its zero creeps towards the reading. 0 = off (the default) |
| `void setSmoothingAll(float alpha)` | smoothing per sample, clamped to 0.02 to 1 (1 = none). Default 0.5 |
| `void tareAll(uint8_t samples = 8)` | non-blocking zero of every cell over `samples` conversions; a cell that is not answering is not waited for |
| `bool taring() const` | a tare started by `tareAll()` is still running |
| `bool calibrate(uint8_t index, float knownForce, uint32_t nowMs)` | calibrates one cell against a known signed force and raises `kEventCalibrated` |
| `void reportTo(Structure* structure)` | lets the array raise `kEventTare` and `kEventCalibrated` through the structure, so the lights flash and the buzzer beeps |
| `LoadCell& cell(uint8_t index)` | one cell, for per-cell settings |
| `Hx711Bank& bank()` | the raw driver (the [SelfTest](../examples/SelfTest/SelfTest.ino) example reads raw counts through it) |
| `count()`, `poll(nowMs)`, `read(index, force)`, `overloaded()` | the `SensorArray` interface; `Sculpture::update()` calls these |

The overload flag of a cell rises at 90 % of its rated capacity and clears below 80 % ([LoadCell.cpp](../src/itruss/drivers/LoadCell.cpp)).

Per-cell settings go through `cell(i)`, a `LoadCell` ([LoadCell.h](../src/itruss/drivers/LoadCell.h)):

| `LoadCell` function | Does |
|---|---|
| `void setCalibration(float countsPerUnit, int32_t zero)` | scale in ADC counts per force unit, and the zero in counts. Choose the sign of the scale so that tension reads positive. A scale of (almost) zero is ignored |
| `void tare(uint8_t samples = 8)` | zero this cell only (no tare event) |
| `bool calibrate(float knownForce)` | derive the scale from the force acting now; `false` if the cell is faulted, has fewer than 3 samples, is taring, `knownForce` is zero, or it reads under 400 counts from zero. Raises no event: use `LoadCellArrayBase::calibrate()` for the flash and beep |
| `void setRatedCapacity(float rated)`, `void setSmoothing(float alpha)`, `void setZeroTracking(float window, uint16_t holdMs = 4000)` | per-cell versions of the `...All()` calls |
| `float force() const` | calibrated force; 0 while a tare runs |
| `bool valid() const`, `uint8_t fault() const` | health: `LoadCell::kFaultNone`, `kFaultMissing`, `kFaultRailed`, `kFaultFrozen` |
| `bool overloaded() const` | near the rated capacity |
| `countsPerUnit()`, `zero()`, `ratedCapacity()`, `filteredCounts()`, `lastRaw()`, `taring()` | readback |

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

Both return the sensor index, or `kNone` once the `Sensors` template size is used up. Indices are checked by `begin()`: a sensor on a member or load point that does not exist makes it return `kConfigUnobservable`. `structure().clearSensors()` forgets them all.

A load sensor reads positive when it pushes the joint along the load point's direction; with the presets' downward load points, a hanger pulling down reads positive ([PrattBridge](../examples/PrattBridge/PrattBridge.ino)).

The sensors must be able to tell the load points apart: at least as many independent sensors as load points. Extra sensors average out noise. [THEORY.md](THEORY.md) explains the least-squares estimate.

In direct mode there is nothing to add: `beginDirect()` makes sensor *i* the member sensor of member *i*.

### When a sensor fails

A cell is declared faulty, and `read()` returns `false` for it, when:

| Fault | Condition |
|---|---|
| `kFaultMissing` | no conversion within the HX711 timeout (600 ms by default, `bank().setTimeoutMs()`) |
| `kFaultRailed` | 4 conversions in a row at the end of the ADC range |
| `kFaultFrozen` | the same conversion result repeated 12 times in a row |

A faulty cell recovers by itself when it delivers good data again. Nothing ever waits for a missing amplifier.

When a reading becomes invalid the structure raises `kEventSensorLost` (index = sensor) and treats that sensor as 0; when it recovers, `kEventSensorBack`. What follows depends on the mode:

- **Model mode.** The load estimator is rebuilt from the remaining sensors. If they can still resolve the load points, the sculpture carries on and the lost cell's member is simply inferred. If not, the structure enters `kStateFault`, raises `kEventFault`, shows no forces, and blinks amber; when enough sensors are back it raises `kEventFaultCleared` and returns to rest.
- **Direct mode.** Only the member of the lost cell is affected: its `MemberState::faulted` is set, it shows 0, and its pixels blink amber. There is no `kStateFault`.

## Behaviour tuning

### `Behavior`

`sculpture.behavior()` returns the `Behavior` struct ([Structure.h](../src/itruss/core/Structure.h)) that drives the failure state machine. Change fields before or after `begin()`; they are read on every update (except `quietForce`, below).

| Field | Type | Default | Meaning |
|---|---|---|---|
| `warnRatio` | `float` | 0.70 | utilization where a member starts to complain (`kMemberWarning`) |
| `criticalRatio` | `float` | 0.90 | utilization where it looks about to go (`kMemberCritical`) |
| `instantSnapRatio` | `float` | 1.30 | above this a member snaps without waiting for `snapDwellMs` |
| `quietForce` | `float` | 0 | loads below this count as hands off. 0 = automatic: 4 % of the smallest member capacity, or 0.2 if no member has a limit. Read when `begin()` runs |
| `restTimeoutMs` | `uint32_t` | 8000 | quiet time before the structure returns to rest |
| `snapDwellMs` | `uint16_t` | 150 | time above the limit before a snap; filters out knocks |
| `healDelayMs` | `uint16_t` | 2500 | quiet time before a broken structure heals itself |
| `healAnimMs` | `uint16_t` | 1500 | duration of the heal phase |
| `smoothingMs` | `uint16_t` | 70 | time constant of the displayed force; 0 = no smoothing |
| `directCollapseCount` | `uint8_t` | 0 | direct mode only: collapse after this many snaps; 0 = never |
| `snapEnabled` | `bool` | `true` | `false` = colours only, nothing ever breaks |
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

`setPalette(const Palette&)` copies the colours. A custom palette is not stored by [`Settings`](#persistence): a saved record falls back to palette 0.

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

**`DiscreteLeds<Count>`** drives plain LEDs: each "pixel" is up to three LEDs on their own pins, one `LedPins {red, green, blue}` per member. Use `kNone` for a colour that is not fitted.

```cpp
explicit DiscreteLeds(const LedPins* pins, bool activeLow = false);
```

| Function | Does |
|---|---|
| `void begin()` | sets the pins as outputs, LEDs off |
| `void service()` | software dimming of pins without hardware PWM; call on every pass of `loop()` if any LED is on such a pin |
| `static bool softwareDimmed(uint8_t pin)` | `true` if that pin is dimmed in software |

PWM pins are dimmed with `analogWrite()`. Software dimming is flicker-free at medium and high brightness and shimmers at very low brightness. `DiscreteLedSink` is the same class with caller-provided working memory (6 bytes per member).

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

**`BuzzerAudio`** ([ArduinoHal.h](../src/itruss/arduino/ArduinoHal.h)) plays every sound as a short tone sequence on one pin through `tone()`: a piezo buzzer, or a small speaker behind a transistor.

```cpp
BuzzerAudio buzzer(ITRUSS_PIN_BUZZER);
sculpture.attachAudio(&buzzer);
```

It is a `ToneSequencer` ([ToneSequencer.h](../src/itruss/drivers/ToneSequencer.h)) bound to a `TonePin`; it also offers `busy()` and `current()`. For a tone source other than `tone()`, construct `ToneSequencer(ToneOutput& output)` yourself.

**`DfPlayer`** ([DfPlayer.h](../src/itruss/drivers/DfPlayer.h)) plays the sample pack from a DFPlayer Mini module over a serial line. It needs only the board's TX pin. Copy `extras/sounds/sdcard/mp3` to the card ([SOUND.md](SOUND.md)).

| Member | Does |
|---|---|
| `explicit DfPlayer(ByteSink& port)` | `port` is usually a `StreamPort` around `Serial1` or a `SoftwareSerial` |
| `void begin(uint8_t volume, uint32_t nowMs)` | volume 0 to 30; the module is given 1.5 s to index the card before the first command |
| `void setVolume(uint8_t volume)` | values above 30 are clamped |
| `uint16_t creakGapMs` | minimum time between two creak samples (default 1100) |

```cpp
StreamPort dfPort(Serial1);
DfPlayer audio(dfPort);
// setup():
Serial1.begin(9600);
audio.begin(24, millis());
sculpture.attachAudio(&audio);
```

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

`Console` ([Console.h](../src/itruss/app/Console.h)) is the command line for calibrating and tuning without re-flashing, and the source of the JSON telemetry stream. It needs about 9 KB of flash, so ClassicTriangle and TwoCellTriangle build it in only where `ITRUSS_BOARD_BIG` is 1; the Calibration example always includes it. The commands are listed in [SERIAL_CONSOLE.md](SERIAL_CONSOLE.md).

Fill a `ConsoleTargets` with whatever the console may talk to. Its constructor sets every pointer to `nullptr`; only `structure` is required, the others can stay `nullptr`:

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
| `void begin()` | prints the banner (version, member and sensor count, and the `begin()` result in words) and registers as an event listener. Call after `sculpture.begin()` |
| `void update(uint32_t nowMs)` | reads pending input, runs completed lines, emits telemetry; never blocks |
| `void setStreamMs(uint16_t periodMs)` | telemetry period; 0 = off (the default) |
| `void setWatch(bool on)` | print the load-cell readings a few times a second |
| `void execute(const char* line, uint32_t nowMs)` | run one command line as if typed |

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

Member and cell numbers on the console are 1-based (M1 is member 0).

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
| `kEventAlarm` | a load cell is near its real, physical rating | 0 | 0 |
| `kEventAlarmCleared` | the alarm is over | 0 | 0 |
| `kEventTare` | a `tareAll()` finished (needs `cells.reportTo()`) | 0 | 0 |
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

`onEvent()` runs inside `sculpture.update()`; a tare event comes from inside `cells.poll()` (which `sculpture.update()` calls) and a calibration event from inside `cells.calibrate()`. Keep it short and never block in it. `structure().raise(type, index, value, nowMs)` sends an event of your own to every listener.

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
| `bool alarm() const` | the hardware-protection alarm is on |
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
| `void heal(uint32_t nowMs)` | mend everything now (if anything is broken or the structure has collapsed) |
| `bool snapMember(uint8_t member, uint8_t failure, uint32_t nowMs)` | break a member on purpose; `failure` is `kFailBuckle`, anything else counts as a rupture. `false` before `begin()`, for an invalid or already snapped member, or while collapsed or healing |
| `void setAlarm(bool active)` | switch the hardware-protection alarm |

With a sensor array attached, `Sculpture::update()` sets the alarm from the array's `overloaded()` on every pass, which overrides your own `setAlarm()` calls; call it yourself only without attached sensors or while injecting loads.

### Injecting loads and the demo player

For demos, the simulator and tests the sensors can be overridden:

| Function | Mode | Does |
|---|---|---|
| `void injectLoads(const float* loads)` | model | uses `loads[0 .. loadCount() - 1]` instead of the estimate; ignored in direct mode |
| `void injectMemberForces(const float* forces)` | direct | uses `forces[0 .. memberCount() - 1]` as the member readings; ignored in model mode |
| `void clearInjection()` | both | back to the sensors |
| `bool injected() const` | both | injection is active |

The injected values stay until replaced or cleared. While injecting, `Sculpture::update()` still services the sensors but does not use them.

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

Stored: each load cell's scale and zero, the palette id, `brightness`, `maxMilliamps`, `snapEnabled`, the sound `enabled` switch, `flow`, `attract` and `creakDensity`. Not stored: member capacities, the truss, the rest of `Behavior`, a custom palette.

| Member | Does |
|---|---|
| `explicit Settings(Storage& storage, uint16_t baseAddress = 0)` | the record occupies `size(cellCount)` bytes from `baseAddress` |
| `bool load(const SettingsTargets& targets)` | applies a stored record; `false` if there is none, it fails its checks, or it was saved for a different number of cells |
| `void save(const SettingsTargets& targets)` | writes the record |
| `void erase()` | invalidates the stored record |
| `static uint16_t size(uint8_t cellCount)` | 12 + 8 × `cellCount` + 2 bytes |

`SettingsTargets` names what is saved and restored; any pointer may be `nullptr`, and unlike `ConsoleTargets` it has no constructor, so set all four:

| Field | Type |
|---|---|
| `structure` | `Structure*` |
| `lights` | `LightEngine*` |
| `sound` | `SoundEngine*` |
| `cells` | `LoadCellArrayBase*` |

`BoardStorage` ([Peripherals.h](../src/itruss/arduino/Peripherals.h)) is the `Storage` for the board's EEPROM, or its flash emulation on ESP32, ESP8266 and RP2040. Call `begin(uint16_t size = 256)` in `setup()`; it reserves the emulated area where there is one. On cores without an EEPROM library (SAMD, mbed) it is a placeholder that keeps nothing, and `BoardStorage::persistent()` returns `false`. Define `ITRUSS_HAS_EEPROM` before the include to override the detection.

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

`settings.save(settingsTargets())` stores the current values; the console's `save` command does the same when its `settings` target is set ([SERIAL_CONSOLE.md](SERIAL_CONSOLE.md), [CALIBRATION.md](CALIBRATION.md)).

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

Measured with avr-gcc ([BOARDS.md](BOARDS.md) has the full tables):

| Sketch | Board | Flash | Static RAM |
|---|---|---|---|
| Minimal (direct, 3 members) | Uno | 23194 B (71 %) | 979 B |
| ClassicTriangle (direct, 3 members) | Uno | 24654 B (76 %) | 1010 B |
| TwoCellTriangle (`Sculpture<3, 3, 2, 2>`) | Uno | 29800 B (92 %) | 998 B |
| SimulatedDemo (`Sculpture<12, 23, 5, 5>`) | Mega 2560 | 30008 B | 3444 B |
| PrattBridge (`Sculpture<12, 23, 5, 5>`) | Mega 2560 | 46052 B (18 %) | 4210 of 8192 B |

The 23-member bridge needs more than the 2 KB of RAM of an Uno; `ITRUSS_BOARD_BIG` is 1 on boards that have it.

### What `begin()` returns

`begin()` and `beginDirect()` return a `ConfigError`; `structure().error()` returns the last one. Until a `begin()` succeeds, `Structure::update()` does nothing, so no forces are shown and no events are raised. `Console::begin()` prints the result in words.

| `ConfigError` | Meaning | Fix |
|---|---|---|
| `kConfigOk` | ready | |
| `kConfigNotStarted` | `begin()` has not been called | |
| `kConfigEmpty` | no members (also the result of a preset that returned `false`) | describe the truss before `begin()`; check the preset's arguments and the template sizes |
| `kConfigUnstable` | the truss is a mechanism: fewer than 3 restraints, or not enough members to hold it still | check supports and bracing; `truss().indeterminacy()` must not be negative |
| `kConfigUnobservable` | the sensors cannot resolve the load points, or a sensor refers to a member or load point that does not exist | add or move sensors; check the indices passed to `addMemberSensor()` / `addLoadSensor()` |
| `kConfigNoMemory` | storage too small for this truss (solver or estimator), or in direct mode more members than the `Members` or `Sensors` size | raise the `Sculpture<>` sizes |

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
| Default board pins for HX711 data | 6 entries in `ITRUSS_PIN_HX_DATA` (3 usable on ESP8266, `ITRUSS_DEFAULT_HX_MAX`) | [BoardProfile.h](../src/itruss/boards/BoardProfile.h) |
| Force without a limit | `kNoLimit` (1.0e30) | [Platform.h](../src/itruss/core/Platform.h) |

The version is available as `ITRUSS_VERSION_STRING` (`"3.0.0"`) and `ITRUSS_VERSION_MAJOR`, `ITRUSS_VERSION_MINOR`, `ITRUSS_VERSION_PATCH`.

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

**`Hal`** ([Hal.h](../src/itruss/drivers/Hal.h)): the board services the HX711 driver uses. `ArduinoHal` implements it with the Arduino API.

```cpp
virtual void pinOutput(uint8_t pin) = 0;
virtual void pinInput(uint8_t pin, bool pullUp) = 0;
virtual void pinWrite(uint8_t pin, bool high) = 0;
virtual bool pinRead(uint8_t pin) = 0;
virtual void delayMicros(uint16_t microseconds) = 0;
virtual void enterCritical() = 0;   // begin a section that must not be interrupted
virtual void exitCritical() = 0;
```

**`ToneOutput`** ([Hal.h](../src/itruss/drivers/Hal.h)): a tone source for `ToneSequencer`. `TonePin` implements it with `tone()`.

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
virtual void writeByte(uint8_t value) = 0;
```

**`Storage`** ([Settings.h](../src/itruss/app/Settings.h)): non-volatile bytes for `Settings`. `BoardStorage` implements it.

```cpp
virtual uint8_t readByte(uint16_t address) = 0;
virtual void writeByte(uint16_t address, uint8_t value) = 0;
virtual void commit() = 0;                  // flush on platforms that buffer writes
```

**`CharDisplay`** ([StatusDisplay.h](../src/itruss/app/StatusDisplay.h)): a character display for `StatusDisplay`. `LcdDisplay<Lcd>` implements it.

```cpp
virtual void setCursor(uint8_t column, uint8_t row) = 0;
virtual void writeChar(char c) = 0;
```

**`EventListener`** ([Structure.h](../src/itruss/core/Structure.h)): see [Events](#events).

```cpp
virtual void onEvent(const Event& event, uint32_t nowMs) = 0;
```
