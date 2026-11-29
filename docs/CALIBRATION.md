# Calibration

How the firmware turns HX711 counts into pounds, how to find the zero and the scale of each load cell, which force to type when a cell sits inside a truss, and where the result is kept. Do this once per sculpture, after the wiring has passed steps 1 to 3 of the [first power-up](BRINGUP.md).

## From counts to pounds

Each load cell is a [`LoadCell`](../src/itruss/drivers/LoadCell.h) object inside a [`LoadCellArray`](../src/itruss/drivers/LoadCellArray.h). Every conversion the HX711 delivers goes through the same steps:

1. **Fault checks.** A railed, frozen or missing signal marks the cell as faulty (see [below](#when-a-reading-is-not-trusted)).
2. **Spike rejection.** From the third sample on, the value used is the median of the last three raw readings, so a single wild sample is ignored.
3. **Smoothing.** An exponential filter: `filtered += (value - filtered) * alpha`. The first three samples set the filter directly.
4. **Zero and scale.** `force = (filtered - zero) / countsPerUnit`.
5. **Zero tracking and overload**, if switched on.

The two calibration numbers are therefore:

| Number | Meaning | Set with |
|---|---|---|
| `zero` | ADC counts with no load on the cell | `tare()`, `setCalibration()`, the console's `tare` |
| `countsPerUnit` | ADC counts per unit of force; in this project, per pound | `calibrate()`, `setCalibration()`, the console's `cal` and `scale` |

The unit is whatever you calibrate in. Everything else (member capacities, `limit`, the LCD's `lb`) only has to use the same one; the examples use pounds throughout.

### Sign convention

Tension reads positive, compression negative, everywhere in the firmware: the member forces, the colours, the telemetry.

The sign of `countsPerUnit` sets the polarity of a cell. Whether a cell's counts rise or fall when its member is stretched depends on how it is mounted and wired, so a cell that is mounted the other way round simply needs a negative scale. You do not have to work this out: `cal` takes a *signed* force and derives the sign of the scale from it. Calibrate a squeezed member with a negative force and the scale comes out with whatever sign makes compression read negative on that cell.

A fixed starting scale such as `cells.setCalibrationAll(27470.0f)` is positive for every cell, so before calibration some members may show the wrong colour. That is expected.

### The settings of one cell

| Function | Type | Default | Meaning |
|---|---|---|---|
| `setCalibration(countsPerUnit, zero)` | `float`, `int32_t` | `1.0`, `0` | Set both numbers. A scale within ±1e-6 of zero is ignored and the previous scale kept. |
| `tare(samples)` | `uint8_t` | `8` | Average the next `samples` conversions and use that as the new zero. Non-blocking. |
| `calibrate(knownForce)` | `float` | | Derive `countsPerUnit` from the force acting now. |
| `setSmoothing(alpha)` | `float` | `0.5` | Filter factor per sample, clamped to 0.02 ... 1 (1 = no smoothing). |
| `setZeroTracking(window, holdMs)` | `float`, `uint16_t` | `0`, `4000` | Creep the zero towards readings that stay below `window`. `window` 0 = off. |
| `setRatedCapacity(rated)` | `float` | `0` | Physical rating of the cell; enables the overload alarm. 0 = unknown. |

`LoadCellArray` has an "all cells" version of most of them: `tareAll(samples = 8)`, `setCalibrationAll(countsPerUnit)` (keeps each cell's zero), `setSmoothingAll(alpha)`, `setZeroTrackingAll(window, holdMs = 4000)` and `setRatedCapacityAll(rated)`. A single cell is reached with `cells.cell(i)`, counting from 0.

### Tare

`tare()` is non-blocking. While it runs, the cell reports a force of exactly 0 (so the raw offset of an unzeroed cell never lights the sculpture up at power-up) and it cannot be calibrated. With 8 samples it takes 0.8 s at the HX711's 10 samples per second, 0.1 s at 80.

`tareAll()` finishes when every cell that is answering has finished; a cell that is not answering is not waited for. When the array has been connected to the structure with `cells.reportTo(&sculpture.structure())`, the end of a tare raises `kEventTare`: a short green flash on the whole strip and the tare beep.

Every example sketch with load cells, except Calibration, tares all cells at the end of `setup()`. Keep hands off the sculpture for the first second after power-up, or tare again afterwards.

### Calibrate

`calibrate(knownForce)` divides the current filtered reading, minus the zero, by the force you say is acting:

```text
  countsPerUnit = (filtered - zero) / knownForce
```

It refuses, and returns `false`, when:

- the cell is faulty;
- fewer than 3 samples have arrived since start-up or since the last fault (the median filter is not yet full);
- a tare is still running;
- `knownForce` is zero;
- the reading is less than 400 counts away from the zero. At 27470 counts per pound that is about 0.015 lb; use a load well above it.

Three samples is the minimum the code accepts, not what you should wait for. The filter needs a second or two after the load goes on to settle; wait until the live reading stops moving before typing `cal`.

Through `LoadCellArray::calibrate(index, knownForce, nowMs)`, a successful calibration also raises `kEventCalibrated` (a cyan flash and the tare beep) when the array reports to a structure.

### Zero tracking

Load cells and amplifiers drift slowly with temperature. With zero tracking on, a cell whose force stays below `window` for `holdMs` has its zero moved towards the reading, by 3 % of the remaining error per sample and at least one count, so a member does not keep glowing after a few hours in a warm room.

It is off by default. The examples switch it on with small windows:

| Sketch | Call |
|---|---|
| ClassicTriangle | `cells.setZeroTrackingAll(0.05f)` |
| PrattBridge | `cells.setZeroTrackingAll(0.1f)` |
| Legacy2021Hardware | `cells.setZeroTrackingAll(0.03f)` |

Zero tracking only acts below the window. A load larger than the window is never tracked away; a load smaller than the window that is left in place for longer than `holdMs` will be. Keep the window below the smallest force you want the sculpture to show.

### Rated capacity and the overload alarm

`setRatedCapacity()` is for protecting the hardware, not for the virtual failures. Give it the real rating of the cell in the same unit as the calibration. A cell then reports `overloaded()` once its force reaches 90 % of the rating, and stops at 80 % (hysteresis).

While any cell is overloaded the structure raises `kEventAlarm`: the whole strip alternates red and white, the alarm sound repeats every 0.7 s and the LCD shows `!! TOO MUCH !!` / `ease off`. When the load comes off, `kEventAlarmCleared`.

| Sketch | Rating | Alarm at |
|---|---|---|
| ClassicTriangle | `kCellRatingPounds = 0.0f` (unknown) | never |
| PrattBridge | `kCellRatingPounds = 110.0f` ("50 kg cells") | 99 lb |

Set your own cells' rating; 0 leaves the cells unprotected.

The alarm only works if the scale is right. A cell calibrated at ten times its real sensitivity reports a tenth of the real force and raises the alarm at ten times the intended load.

### When a reading is not trusted

| Fault | `fault()` | Cause |
|---|---|---|
| none | `LoadCell::kFaultNone` (0) | |
| missing | `LoadCell::kFaultMissing` (1) | the HX711 delivered nothing for 600 ms (`Hx711Bank::setTimeoutMs`) |
| railed | `LoadCell::kFaultRailed` (2) | 4 readings in a row at the end of the ADC range (8388607 or -8388608) |
| frozen | `LoadCell::kFaultFrozen` (3) | 12 repeats of exactly the same reading in a row |

A faulty cell reports 0 and `valid()` is false. The first good sample clears the fault and restarts the filter, so a calibration has to wait for three fresh samples again. What the sculpture shows in each case is in [Troubleshooting](TROUBLESHOOTING.md#amber-double-blink).

## Which force to type

`cal <cell> <force>` wants the force acting **on that cell**, signed: positive if the member holding the cell is being stretched, negative if it is being squeezed. How you get that number depends on where the cell is.

### Direct mode: a cell in every member

In direct mode (`DirectSculpture`, as in Minimal and ClassicTriangle) each member shows its own cell. Load the member with a known force in line with it: hang a weight from it, or pull it with a spring scale. The force is the weight, positive for a pull, negative for a push.

Inside an assembled truss a weight produces a different force in each member. Use the influence numbers below.

### Model mode: a cell inside a member

A weight *W* on a load point puts a fixed fraction of *W* into every member. The solver knows that fraction: `sculpture.structure().solver().influence(member, load)` is the force in `member` per unit load on `load` (positive = tension).

For the 60-60-60 triangle of `presets::equilateralTriangle()` with a weight hanging from the apex (load point 0, straight down), see [THEORY.md](THEORY.md#from-loads-to-member-forces):

| Member | Influence | 0.2969 lb (the 2021 reference weight) |
|---|---|---|
| 0, bottom tie | +0.289 (= 1/(2√3)) | `+0.0857` |
| 1, right rafter | -0.577 (= -1/√3) | `-0.1714` |
| 2, left rafter | -0.577 | `-0.1714` |

Which cell sits in which member is set by the order of `addMemberSensor()` calls, so take the console's cell number from your sketch:

| Sketch | cell 1 (member index in code) | cell 2 | cell 3 |
|---|---|---|---|
| TwoCellTriangle | 2, left rafter | 1, right rafter | |
| Legacy2021Hardware | 0, bottom tie | 1, right rafter | 2, left rafter |
| ClassicTriangle (direct mode) | 0, bottom tie | 1, right rafter | 2, left rafter |

With the 2021 weight on the apex of the Legacy2021Hardware build, that gives `cal 1 0.0857`, `cal 2 -0.1714` and `cal 3 -0.1714`.

The 2021 sketch divided the weight by one "configuration factor" (1.73 for this triangle) and used the result for every cell: right for the two rafters, twice too much for the tie, and with the wrong sign for the members in compression. [REVIEW.md](REVIEW.md) has the details.

For any other truss, print the numbers from your own sketch once, after `begin()`:

```cpp
// In setup(), after sculpture.begin(millis()) and Serial.begin(115200):
const Structure& s = sculpture.structure();
for (uint8_t cell = 0; cell < s.sensorCount(); ++cell) {
  if (s.sensor(cell).kind != kSensorMember) continue;  // a cell at a load point reads the load itself
  Serial.print(F("cell "));
  Serial.print(cell + 1);
  Serial.print(F(": force per unit load on load point 1 = "));
  Serial.println(s.solver().influence(s.sensor(cell).index, 0), 4);
}
```

Multiply by the weight you will hang on load point 1 (index 0) and type the results with `cal`. If an influence is close to zero, that member hardly feels the weight on that load point; calibrate it with a weight on another load point (`influence(member, k)`), or the reading will be refused as too close to zero.

`examples/Legacy2021Hardware` does exactly this on a long press of its button; see [below](#legacy2021hardware-one-button-calibration).

### Model mode: a cell at a load point

A cell under a push pad or above a hanger (`addLoadSensor()`, as in PrattBridge) reads the applied load directly, not a member force. Hang the weight from that hanger and type the weight itself. The presets count a downward load as positive, so a weight hanging from a hanger is `cal <cell> <weight>` with a positive weight.

## Step by step with the Calibration sketch

[`examples/Calibration`](../examples/Calibration/Calibration.ino) is a small sketch with only the load cells, the console and the settings store. It is small (58 % of an Uno's flash) and is the way to calibrate a board whose main sketch has no console, such as ClassicTriangle on an Uno or Nano.

It uses the shared-clock wiring of the board profile (`ITRUSS_PIN_HX_CLOCK`, `ITRUSS_PIN_HX_DATA`). It does not fit the 2021 wiring with one clock pin per amplifier; for that build use [Legacy2021Hardware](#legacy2021hardware-one-button-calibration).

1. **Set the number of cells.** Edit `kCells` (3 by default, up to 6 with the default pins) to match the sketch you will run afterwards. The stored record is only accepted by a sketch with the same number of cells: 3 for ClassicTriangle, 5 for PrattBridge.
2. **Upload** and open the serial monitor at **115200 baud**. Line ending: Newline (Carriage return and Both NL & CR work too; "No line ending" does not).
3. **Watch the live readings.** The sketch starts with `watch` on: one line every 0.4 s with the force of every cell. The sketch does not tare at start-up. With no stored record, the numbers before a tare are just the raw offsets divided by the starting scale of 27470 counts per pound; if a record was loaded (`Stored calibration loaded.`), they use its scales and zeros. A cell that shows `FAULT` is not delivering data; go back to [step 3 of the first power-up](BRINGUP.md#step-3-one-load-cell-on-the-bench).
4. **Tare.** Hands off, nothing hanging on the sculpture, then type `tare`. After about a second every cell reads close to `+0.000`.
5. **Calibrate one cell.** Apply a known load, wait until its reading settles, then type `cal <cell> <force>` with the signed force from [the section above](#which-force-to-type). The reply gives the new scale; the live reading now shows the force you typed.
6. **Take the load off.** The reading should return to about zero. If it does not, tare again and repeat step 5.
7. **Repeat** steps 5 and 6 for every other cell. In a truss, one weight on one load point loads every member at once, so you can type all the `cal` lines while it hangs.
8. **Check.** `status` prints the raw reading, zero, scale and force of every cell. Put the weight back on and compare the forces with what you expect. Press on each member by hand: tension must read positive, compression negative.
9. **Save.** `save` writes the scales and zeros to EEPROM. The other sketches with a settings store (ClassicTriangle, PrattBridge, Legacy2021Hardware) load them at start-up.

On a board without EEPROM the sketch says so at start-up (`(this board has no EEPROM: copy the scales from `status` into your sketch)`); see [Boards without EEPROM](#boards-without-eeprom).

### What it looks like

A session on a three-cell triangle with the 2021 reference weight. Lines you type are shown after `>`; the serial monitor does not echo them. The numbers are illustrative: yours will differ.

```text
Interactive Truss 3.0.0
type 'help'
No stored calibration yet.
1. Hands off the sculpture, then type:   tare
2. Load ONE member with a known force:   cal <cell> <force>
     e.g. cal 2 -0.171   (cell 2 squeezed with 0.171 lb)
3. Repeat for the other cells, check:    status
4. Keep it:                              save
Live readings below; type  watch  to switch them off.
1:+1.865  2:-0.732  3:+10.957
1:+1.865  2:-0.732  3:+10.956
> tare
taring - keep hands off
1:+0.000  2:+0.000  3:+0.000
1:+0.001  2:+0.000  3:+0.002
  (hang 0.2969 lb from the apex and wait for the readings to settle)
1:-0.091  2:-0.164  3:+0.172
> cal 1 0.0857
cell 1 scale -29204.31  ('save' to keep)
> cal 2 -0.1714
cell 2 scale 26296.42  ('save' to keep)
> cal 3 -0.1714
cell 3 scale -27597.10  ('save' to keep)
1:+0.086  2:-0.171  3:-0.171
> watch off
watch off
> status
  cell 1 raw 48733 zero 51236 scale -29204.31 force 0.086
  cell 2 raw -24617 zero -20110 scale 26296.42 force -0.171
  cell 3 raw 305707 zero 300977 scale -27597.10 force -0.171
> save
saved
```

Cells 1 and 3 came out with a negative scale: their counts fall when their member is stretched. That is the [sign convention](#sign-convention) at work, not an error.

The other replies you may see:

| Reply | Meaning |
|---|---|
| `usage: cal <cell> <force>   e.g. cal 1 -0.17` | the cell number is missing or out of range, or the force is missing |
| `reading too close to zero - apply the load first` | `calibrate()` refused: less than 400 counts from the zero, a tare still running, too few samples, or a faulty cell |
| `usage: scale <cell> <counts per unit>` | the cell number is missing or out of range, the scale is missing, or it is within ±0.001 of zero |
| `no load cells attached` | the sketch gave the console no `LoadCellArray` |
| `no settings store on this board` | the sketch gave the console no `Settings` object (`save`, `load`) |
| `nothing valid stored` | `load` found no record, a damaged one, or one for a different number of cells |
| `stored settings erased` | `wipe` |

Cell numbers on the console start at 1; in code, `cells.cell(0)` is cell 1.

### Console commands used for calibration

| Command | Does |
|---|---|
| `tare` | `tareAll()`: zero every cell. Replies `taring - keep hands off`. |
| `cal <n> <force>` | calibrate cell *n* against the signed force acting on it now |
| `scale <n> <counts>` | set the counts per unit of cell *n* directly, keeping its zero; a negative value flips its polarity |
| `watch [on\|off]` | live readings of every cell, 2.5 lines a second; without an argument it toggles |
| `status` | raw reading, zero, scale and force of every cell (plus the structure, if the sketch has one) |
| `save` / `load` / `wipe` | write, re-read or invalidate the stored record |

The full list is in [SERIAL_CONSOLE.md](SERIAL_CONSOLE.md).

## Calibrating from the running sketch

### With the console

On boards with more flash than an Uno or Leonardo (`ITRUSS_BOARD_BIG`), ClassicTriangle, TwoCellTriangle, PrattBridge and Legacy2021Hardware have the console built in. The same `tare`, `cal`, `status` commands work there, on the finished sculpture. Differences from the Calibration sketch:

- `watch` starts off; type `watch` to switch it on.
- With the array reporting to the structure, `tare` ends with a green flash and `cal` with a cyan flash, each with the tare beep.
- `save` stores the sketch's current palette, brightness, LED current budget and switches along with the calibration (see [What is stored](#what-is-stored)).
- TwoCellTriangle gives its console no settings store: `save` answers `no settings store on this board`. Copy the scales from `status` into the sketch instead.

### Legacy2021Hardware: one-button calibration

[`examples/Legacy2021Hardware`](../examples/Legacy2021Hardware/Legacy2021Hardware.ino) keeps the 2021 routine of calibrating with a known weight hanging from the apex, with the force fixed for each member:

1. Short press (button on pin 52, to +5 V with a pull-down): tare, with nothing on the sculpture.
2. Hang `kKnownWeight` (0.2969 lb) from the apex.
3. Long press (1.2 s): for every cell, the sketch computes `kKnownWeight * solver().influence(member, 0)` for the member that cell sits in, calls `cells.calibrate()` with it, and saves the settings.

A cell whose reading is too close to zero (or that is not answering) is left as it was; there is no message for it on the LCD. Check with `status` on the console.

## Button shortcuts

| Sketch | Short press | Long press (1.2 s) |
|---|---|---|
| Minimal | no button | |
| ClassicTriangle | tare | next palette (not stored until `save`) |
| TwoCellTriangle | tare | |
| PrattBridge | tare | heal now |
| Legacy2021Hardware | tare | calibrate all cells against `kKnownWeight` on the apex, then save |

`PushButton` reports a short press on release and a long press while the button is still held. The button goes between `ITRUSS_PIN_BUTTON` and GND, using the internal pull-up; the Legacy2021Hardware button goes to +5 V with an external pull-down (`PushButton(kButtonPin, false)`).

## Where calibration is stored

[`Settings`](../src/itruss/app/Settings.h) writes one record to non-volatile storage, starting at address 0 unless the sketch passes another `baseAddress`.

### What is stored

| Bytes | Content |
|---|---|
| 0-1 | magic `iT` (0x69 0x54) |
| 2 | version (`Settings::kVersion`, currently 1) |
| 3 | number of load cells |
| 4 | palette id |
| 5 | brightness |
| 6-7 | LED current budget in mA |
| 8 | flags: bit 0 snap, bit 1 sound, bit 2 flow, bit 3 attract |
| 9 | creak density |
| 10-11 | reserved (0) |
| 12 ... | per cell: `float` countsPerUnit, `int32_t` zero (8 bytes) |
| last 2 | CRC-16/CCITT of everything before |

All values are little endian. A record takes `Settings::size(cellCount)` = 12 + 8 × cells + 2 bytes: 38 for three cells, 54 for five. `save()` only rewrites bytes that changed, to spare the EEPROM.

Member capacities (`limit`) are not stored. Set them in the sketch.

The stored zero is restored too, but every example except Calibration tares at power-up, which replaces it. In practice what carries over is the scale.

### When there is no valid record

`load()` checks the magic, the version, the number of cells and the CRC before it touches anything. If any check fails it returns `false` and the sketch keeps the values it set itself (`setCalibrationAll(kCountsPerPound)` and so on). That covers a factory-fresh EEPROM (all 0xFF), a half-written record, a record from another sketch, and a record saved for a different number of cells. `wipe` writes 0xFF over the first byte, which makes the record invalid.

### What loading replaces

`settings.load()` replaces more than the calibration: palette, brightness, LED current budget, snap, sound, flow, attract and creak density all come from the record. A sketch that sets any of these *before* calling `load()`, as the examples do, has them overwritten when a record exists.

> [!WARNING]
> The Calibration sketch has no lights, so the record it saves carries the defaults: palette 0, brightness 255 and an LED current budget of **0, which means no limit**. ClassicTriangle sets `maxMilliamps = 1500` and then loads that record, so after calibrating with the Calibration sketch its current limiter is off and a full-white effect can draw more than the 5 V supply delivers. On boards with the console, type `power 1500` (your supply's budget) and `save` once. On an Uno or Nano, which have no console in ClassicTriangle, move the line `sculpture.lights().config().maxMilliamps = 1500;` below `settings.load(settingsTargets());` in the sketch.

### Boards without EEPROM

[`Peripherals.h`](../src/itruss/arduino/Peripherals.h) sets `ITRUSS_HAS_EEPROM` to 1 for AVR, megaAVR, Renesas (Uno R4), ESP32, ESP8266, RP2040 (Earle Philhower core), STM32 and Teensy, and to 0 for SAMD (Zero, MKR, Nano 33 IoT) and mbed boards (Nano 33 BLE, the Arduino-mbed Pico core). A sketch can define it before including the library.

With `ITRUSS_HAS_EEPROM` 0, `BoardStorage` is a placeholder: writes are dropped, reads return 0xFF, `BoardStorage::persistent()` is false. `load` then always finds nothing. `save` still answers `saved`, but nothing is kept.

On those boards, calibrate with the console, read the scales with `status` and put them into the sketch:

```cpp
cells.begin(millis());
cells.cell(0).setCalibration(-29204.31f, 0);  // scales from `status`; the zero comes from the tare
cells.cell(1).setCalibration(26296.42f, 0);
cells.cell(2).setCalibration(-27597.10f, 0);
```

The same applies to Minimal and TwoCellTriangle on any board: neither loads stored settings.

On ESP32, ESP8266 and RP2040 the EEPROM is emulated in flash. `BoardStorage::begin(size)` (256 bytes by default) reserves it and `commit()` writes it out; the examples call `storage.begin()` in `setup()` and `save()` commits.

## Starting values

The 2021 build ([`extras/legacy/2021/Truss_Code/config.h`](../extras/legacy/2021/Truss_Code/config.h)) found:

| Constant | Value |
|---|---|
| small round load cell | about 27470 counts per pound |
| larger S-type load cell | about 19470 counts per pound |
| reference weight | 0.2969 lb |

The examples use them as defaults (`kCountsPerPound`: 27470 in ClassicTriangle, TwoCellTriangle and Legacy2021Hardware, 19470 in PrattBridge). They are starting values only: every cell, amplifier and gain differs, and the sign depends on how the cell is mounted. Calibrate each cell.

## See also

- [First power-up](BRINGUP.md): steps 3 and 4 use this procedure.
- [Troubleshooting](TROUBLESHOOTING.md): drift, swapped colours, settings not kept.
- [Serial console](SERIAL_CONSOLE.md): every command.
- [Wiring](WIRING.md) and [Boards](BOARDS.md): which pins the cells use.
