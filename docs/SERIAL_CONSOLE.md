# Serial console

The serial console is a small command line for calibrating, tuning and debugging a sculpture without re-flashing it. The same port carries a JSON telemetry stream, one object per line, for a PC, a browser or a data logger. Everything on this page is implemented in [Console.cpp](../src/itruss/app/Console.cpp) and [Settings.cpp](../src/itruss/app/Settings.cpp).

## Contents

- [Enabling it](#enabling-it)
- [Typing commands](#typing-commands)
- [Commands](#commands)
- [What `save`, `load` and `wipe` keep](#what-save-load-and-wipe-keep)
- [The telemetry stream](#the-telemetry-stream)
- [The `watch` output](#the-watch-output)
- [Reading it from a PC](#reading-it-from-a-pc)

## Enabling it

Open the serial monitor at **115200 baud**. Every example that has a console calls `Serial.begin(115200)`. When the sketch starts, `console.begin()` prints a banner:

```text
Interactive Truss 3.0.0 | members 3 sensors 3 | ok
type 'help'
```

The last field is the result of `begin()` in words. If the sketch's truss cannot work, it shows the reason instead of `ok`:

| `ConfigError` | Banner text |
|---|---|
| `kConfigOk` | `ok` |
| `kConfigEmpty` | `no members defined` |
| `kConfigUnstable` | `truss is a mechanism: check supports and bracing` |
| `kConfigUnobservable` | `sensors cannot resolve the load points` |
| `kConfigNoMemory` | `Sculpture<> sizes too small for this truss` |
| `kConfigNotStarted` | `begin() has not been called` |

A console without a `structure` target (the Calibration example) prints only `Interactive Truss 3.0.0` and `type 'help'`.

### Which examples have it

| Example | Console | Notes |
|---|---|---|
| [Calibration](../examples/Calibration/Calibration.ino) | always | Load cells and settings only, no structure. Starts with `watch` on. |
| [ClassicTriangle](../examples/ClassicTriangle/ClassicTriangle.ino) | `USE_CONSOLE` | Settings, no demo player. |
| [TwoCellTriangle](../examples/TwoCellTriangle/TwoCellTriangle.ino) | `USE_CONSOLE` | No settings store and no demo player: `save`, `load` and `demo` answer that they are not available. |
| [PrattBridge](../examples/PrattBridge/PrattBridge.ino) | always | Settings and demo player. |
| [Legacy2021Hardware](../examples/Legacy2021Hardware/Legacy2021Hardware.ino) | always | Settings, no demo player. |

`Minimal`, `SimulatedDemo` and `SelfTest` have no console.

In ClassicTriangle and TwoCellTriangle the console is controlled by a macro at the top of the sketch:

```cpp
// The serial console needs about 9 KB of flash: on wherever there is room for it.
#ifndef USE_CONSOLE
#define USE_CONSOLE ITRUSS_BOARD_BIG
#endif
```

`ITRUSS_BOARD_BIG` comes from [BoardProfile.h](../src/itruss/boards/BoardProfile.h). It is 0 on the classic 8-bit AVR boards other than the Mega (Uno, Nano, Leonardo, Micro) and 1 on everything else, so on an Uno or Nano these two sketches have no console. Calibrate those boards with the Calibration example, whose `save` stores the result in EEPROM where the other sketches read it at start-up (see [calibration](CALIBRATION.md)). To force the console off on a big board, define `USE_CONSOLE` as 0, for instance by editing the sketch; the CI workflow is set up to build both sketches that way for the Mega with `-DUSE_CONSOLE=0`.

### Adding it to your own sketch

Fill a `ConsoleTargets` with whatever the console may talk to. Every pointer may stay `nullptr`; commands whose target is missing say so.

```cpp
StreamPort serialPort(Serial);
ConsoleTargets consoleTargets() {
  ConsoleTargets t;
  t.structure = &sculpture.structure();
  t.lights = &sculpture.lights();
  t.sound = &sculpture.sound();
  t.cells = &cells;
  t.demo = &demo;          // optional: enables `demo on|off`
  t.settings = &settings;  // optional: enables `save` and `load`
  return t;
}
Console console(serialPort, consoleTargets());

void setup() {
  Serial.begin(115200);
  // ... describe, attach, map ...
  sculpture.begin(millis());
  console.begin();  // after begin(): prints the banner and registers for events
}

void loop() {
  const uint32_t now = millis();
  sculpture.update(now);
  console.update(now);
}
```

`console.execute(const char* line, uint32_t nowMs)` runs one line as if it had been typed; `console.setStreamMs(uint16_t periodMs)` and `console.setWatch(bool on)` do what `stream` and `watch` do, except that `setStreamMs()` takes the period as given (no 20 ms floor). The full class is in [API](API.md#serial-console).

## Typing commands

- A line ends at a carriage return or a line feed, so any line-ending setting of the serial monitor works. Empty lines are ignored.
- Backspace (8) and DEL (127) remove the last character. Other control characters are dropped.
- A line holds at most 39 characters. Anything typed beyond that is discarded, and the first 39 characters are run when the line ends.
- Command words are not case sensitive (`SOUND ON` works). Words are separated by spaces or tabs. Anything after the last argument a command uses is ignored.
- Numbers are decimal, with an optional sign and decimal point (`-0.17`, `+3`, `1500`). There is no exponent notation.
- **Member and cell numbers are 1-based** on the console: `M1` is member 0, `cell 1` is load cell 0. The JSON stream uses 0-based indices.
- The console reads at most 32 bytes per `update()` call so that typing can never stall the lights.

Every reply line ends with `\r\n`.

## Commands

`help` (or `?`) prints this list, verbatim:

```text
status              state and every member
stream <ms>         telemetry every <ms>, 0 = off
watch               live load cell readings on / off
tare                zero all load cells (hands off first)
cal <n> <force>     calibrate cell n: signed force acting on it now
scale <n> <counts>  set counts-per-unit of cell n
limit <t> [c]       capacity of all members: tension [compression]
snap on|off         virtual failure on / off
break <n>           snap member n now
heal                mend everything
palette <0-3>       colours
bright <0-255>      LED brightness
power <mA>          LED current budget, 0 = none
sound on|off
demo on|off         scripted loads instead of sensors
save | load | wipe  settings in EEPROM
```

A command that is not recognised gets `unknown command - type 'help'`. Where a command takes `on|off`, `1` and `0` work too.

### Summary

| Command | Arguments | Needs target | Reply |
|---|---|---|---|
| `help`, `?` | none | none | the list above |
| `status` | none | none | see [status](#status) |
| `stream <ms>` | 0, or 20 to 60000 | `structure` for output | `stream <ms> ms` |
| `watch [on\|off]` | optional | `cells` for output | `watch on` / `watch off` |
| `tare` | none | `cells` | `taring - keep hands off` |
| `cal <n> <force>` | cell 1..count, signed force | `cells` | `cell <n> scale <x>  ('save' to keep)` |
| `scale <n> <counts>` | cell 1..count, counts per unit | `cells` | `ok` |
| `limit <t> [c]` | positive forces | `structure` | `ok` |
| `snap [on\|off]` | optional | `structure` | `snap on` / `snap off` |
| `break <n>` | member 1..count | `structure` | `snap!` |
| `heal` | none | `structure` | `ok` |
| `palette [id]` | 0..3 | `lights` | `palette <id>` |
| `bright [level]` | 0..255 | `lights` | `bright <level>` |
| `power [mA]` | 0..65000 | `lights` | `power <mA> mA` |
| `sound [on\|off]` | optional | `sound` | `sound on` / `sound off` |
| `demo [on\|off]` | optional | `demo` and `structure` | `demo on` / `demo off` |
| `save` | none | `settings` | `saved` |
| `load` | none | `settings` | `loaded` / `nothing valid stored` |
| `wipe` | none | `settings` | `stored settings erased` |

When a target is missing: `tare`, `cal` and `scale` reply `no load cells attached`; `save` and `load` reply `no settings store on this board`; `demo` replies `no demo player`; `limit` and `break` print their usage line. `palette`, `bright` and `power` without lights report 0, and `snap` and `sound` without their target report `off`. `wipe` replies `stored settings erased` even when there is no settings store.

### `status`

Prints the structure, then every member, then every load cell. The first line holds the state (`rest`, `active`, `collapsed`, `healing` or `fault`), ` ALARM` if a load cell is near its rated capacity, the number of broken members, the highest utilization among the intact members, and the estimated LED current of the last frame. In model mode a line per load point follows (`load <k> <value>`), then one line per member: `T` or `C`, the force to two decimals and the utilization in percent; a snapped member shows `BUCKLED` or `RUPTURED` instead, and a direct-mode member whose cell has stopped delivering gets `  SENSOR FAULT`. Each load cell line shows the last raw reading, the zero, the scale (counts per unit), the force to three decimals, and `FAULT <code>` if the cell is not valid.

```text
> status
state active  broken 0  peak 48%  leds 312mA
  load 1 10.00
  load 2 0.00
  M1 T 2.89  14%
  M2 C -5.77  48%
  M3 C -5.77  48%
  cell 1 raw 199712 zero 120330 scale 27470.00 force 2.890
  cell 2 raw -38040 zero 120488 scale 27470.00 force -5.771
  cell 3 raw -38330 zero 120120 scale 27470.00 force -5.768
```

The numbers above are illustrative (a 10 lb load on the apex of the model-mode triangle of the Legacy2021Hardware example, limits 20 lb tension and 12 lb compression; ClassicTriangle runs in direct mode, so it prints no `load` lines); the layout is what the code prints. The `>` marks what was typed and is not echoed by the console. The fault codes are those of `LoadCell::Fault`:

| Code | Name | Meaning |
|---|---|---|
| 1 | `kFaultMissing` | the amplifier stopped delivering conversions |
| 2 | `kFaultRailed` | the reading sits at the end of the ADC range |
| 3 | `kFaultFrozen` | the reading stopped changing |

### `stream <ms>`

Starts the [telemetry stream](#the-telemetry-stream) with one line every `<ms>` milliseconds; `stream 0` stops it. Values from 1 to 19 are raised to 20 (50 lines a second at most). A value above 60000, a negative value or a missing number leaves the period unchanged, so `stream` on its own reports the current period. The stream is off at power-up.

```text
> stream 100
stream 100 ms
> stream 5
stream 20 ms
> stream 0
stream 0 ms
```

### `watch`

Prints the load-cell readings every 400 ms in one compact line ([format](#the-watch-output)). `watch on` and `watch off` set it; `watch` alone toggles it.

```text
> watch on
watch on
1:+2.500  2:-0.012  3:FAULT
1:+2.498  2:-0.010  3:FAULT
> watch
watch off
```

### `tare`

Zeroes every load cell. The tare is non-blocking: each cell averages its next 8 conversions (`LoadCellArrayBase::tareAll()` default), so keep hands off for about a second at 10 samples per second. A cell that is not answering does not hold the others up.

```text
> tare
taring - keep hands off
```

### `cal <n> <force>`

Calibrates cell `n` against the force acting on it right now, and sets its counts per unit to (filtered reading minus zero) divided by `<force>`. The force is **signed**: positive if the member holding the cell is in tension, negative if it is in compression. Tare first, then apply the known load. The new scale is used at once; `save` keeps it.

```text
> cal 2 -3.0
cell 2 scale 2000.00  ('save' to keep)
```

`cal 9 1` (no such cell) or `cal 2` (no force) reply `usage: cal <cell> <force>   e.g. cal 1 -0.17`. The calibration is refused with `reading too close to zero - apply the load first` when the reading differs from the zero by fewer than 400 counts, but also when the force is zero, the cell is faulted, still taring, or has delivered fewer than three samples ([LoadCell.cpp](../src/itruss/drivers/LoadCell.cpp)). What force to type for each member is worked out in [calibration](CALIBRATION.md).

### `scale <n> <counts>`

Sets the counts per unit of cell `n` directly and keeps its zero, for instance to restore a value noted from `status`. The sign sets the polarity (choose it so that tension reads positive). A value between -0.001 and 0.001 is refused with `usage: scale <cell> <counts per unit>`.

```text
> scale 3 1234.5
ok
```

### `limit <t> [c]`

Sets the virtual capacity of **every** member: `<t>` in tension, `[c]` in compression. If `[c]` is missing or not positive, the tension value is used for both. A tension value that is missing or not positive replies `usage: limit <tension> [compression]`. Works in model mode (`TrussModel::setCapacity()`) and direct mode (`Structure::setDirectCapacity()`). Per-member limits and slenderness-based limits can only be set in the sketch.

```text
> limit 30 12
ok
> limit 25
ok
```

Limits are not part of the stored settings; see [below](#what-save-load-and-wipe-keep).

### `snap on|off`

Switches virtual failure on or off (`Behavior::snapEnabled`). With snapping off, members still warn and glow but never break. Without an argument it reports the current setting.

```text
> snap off
snap off
> snap
snap off
```

### `break <n>`

Snaps member `n` at once. The failure mode follows the sign of its current force: compression buckles, anything else ruptures. In a determinate truss such as the triangle this collapses the structure. The command replies `usage: break <member>` if the number is out of range, the member is already broken, the structure is collapsed or healing, or the structure has not been started.

```text
> break 2
snap!
```

### `heal`

Mends every broken member now, through the usual heal animation (`Structure::heal()`). Replies `ok` whether or not anything was broken.

### `palette <0-3>`

Selects a built-in colour scheme. Out-of-range values are ignored and the current palette is reported.

| Id | `PaletteId` | Colours |
|---|---|---|
| 0 | `kPaletteEmberIce` | red-hot tension, ice-blue compression (default) |
| 1 | `kPaletteClassic` | red tension, green compression, as in the 2020/2021 builds |
| 2 | `kPaletteAmberAzure` | amber / azure, the safest pair for colour-blind visitors |
| 3 | `kPaletteNeon` | magenta / lime |

```text
> palette 1
palette 1
> palette 9
palette 1
```

A custom palette set in the sketch with `setPalette(const Palette&)` reports as `palette 4`.

### `bright <0-255>`

Sets the master brightness (`LightConfig::brightness`, default 255). Out-of-range values are ignored.

```text
> bright 100
bright 100
> bright 999
bright 100
```

### `power <mA>`

Sets the LED current budget (`LightConfig::maxMilliamps`); 0 means no limit. Accepts 0 to 65000. Set it to what the supply can spare for the LEDs (see [wiring](WIRING.md)).

```text
> power 1500
power 1500 mA
```

### `sound on|off`

Master mute (`SoundConfig::enabled`). Without an argument it reports the current setting.

```text
> SOUND ON
sound on
```

### `demo on|off`

Starts or stops the scripted loads of the `DemoPlayer` given as the `demo` target. `demo on` heals the structure and starts the script from its first step; `demo off` hands control back to the sensors (`Structure::clearInjection()`). The sketch must call `demo.update()` in `loop()` for the script to run; PrattBridge does. Without an argument it reports whether the demo is running.

```text
> demo on
demo on
```

### `save`, `load`, `wipe`

`save` writes the current settings to the board's EEPROM (or its flash emulation) and replies `saved`. `load` reads them back and replies `loaded`, or `nothing valid stored` if there is no usable record. `wipe` invalidates the stored record and replies `stored settings erased`.

```text
> bright 42
bright 42
> save
saved
> bright 200
bright 200
> load
loaded
> wipe
stored settings erased
> load
nothing valid stored
```

## What `save`, `load` and `wipe` keep

The record is laid out in [Settings.cpp](../src/itruss/app/Settings.cpp), little endian, starting at the `baseAddress` given to `Settings` (default 0):

| Offset | Size | Content |
|---|---|---|
| 0 | 2 | magic `iT` (0x69, 0x54) |
| 2 | 1 | record version (`Settings::kVersion`, 1) |
| 3 | 1 | number of load cells |
| 4 | 1 | palette id |
| 5 | 1 | brightness |
| 6 | 2 | LED current budget, mA |
| 8 | 1 | flags: bit 0 snap, bit 1 sound, bit 2 flow, bit 3 attract |
| 9 | 1 | creak density (`SoundConfig::creakDensity`) |
| 10 | 2 | reserved, 0 |
| 12 | 8 per cell | `float` counts per unit, then `int32_t` zero |
| last | 2 | CRC-16/CCITT of everything before it |

`Settings::size(cellCount)` gives the length: 12 + 8 per cell + 2, so 38 bytes for three cells. `BoardStorage::begin()` reserves 256 bytes on the cores that emulate EEPROM in flash.

So **stored**: each cell's scale and zero, the palette, the brightness, the LED budget, snapping and sound on/off, and the `flow`, `attract` and creak-density settings (the last three have no console command; they are saved as the sketch set them). **Not stored**: member limits (`limit`), the stream period, `watch`, the demo, and everything else the sketch sets in `setup()`.

- `save` only rewrites bytes that changed, to spare the EEPROM.
- `load` applies nothing unless the magic, the version, the number of load cells and the CRC all match. A record saved by a sketch with a different number of cells is ignored.
- `wipe` overwrites the first byte of the record, so `load` finds nothing valid afterwards.
- The examples that have a structure call `settings.load()` in `setup()` before `sculpture.begin()`, then `cells.tareAll()`. A stored zero is therefore replaced by the power-up tare; the stored scale is what matters.
- On boards without an EEPROM library (SAMD, mbed; see `ITRUSS_HAS_EEPROM` in [Peripherals.h](../src/itruss/arduino/Peripherals.h)) `BoardStorage` keeps nothing: `save` still replies `saved`, but `load` finds nothing. Put the scales from `status` into the sketch with `setCalibration()` instead.

## The telemetry stream

After `stream <ms>` the console prints one JSON object per line, every `<ms>` milliseconds, plus one line per event as it happens. Nothing is printed while the stream is off, events included. A console without a `structure` target prints no telemetry.

### Telemetry line

```json
{"t":48210,"s":1,"a":0,"L":[10.00,0.00],"F":[2.89,-5.77,-5.77],"U":[14,48,48],"P":[0,0,0]}
```

The values are illustrative (same situation as the `status` example above); the keys, their order and the number formats are what [Console.cpp](../src/itruss/app/Console.cpp) prints.

| Key | Type | Unit | Meaning |
|---|---|---|---|
| `t` | integer | ms | the `nowMs` passed to `console.update()`, normally `millis()` |
| `s` | integer | | `StructureState`: 0 `kStateRest`, 1 `kStateActive`, 2 `kStateCollapsed`, 3 `kStateHealing`, 4 `kStateFault` |
| `a` | 0 or 1 | | 1 while the hardware-protection alarm is on (a load cell near its rated capacity) |
| `L` | array of numbers, 2 decimals | force units (lb in the examples) | the load at each load point, in load-point order. Empty (`[]`) in direct mode |
| `F` | array of numbers, 2 decimals | force units | the smoothed axial force in each member, in member order; positive = tension, negative = compression |
| `U` | array of integers | percent | utilization of each member, `|force| / capacity`, rounded. 100 = at its limit. 0 for a member without a limit and for a snapped member |
| `P` | array of integers | | `MemberPhase` of each member: 0 `kMemberOk`, 1 `kMemberWarning`, 2 `kMemberCritical`, 3 `kMemberSnapped`, 4 `kMemberHealing` |

`F`, `U` and `P` have one entry per member, so a three-member triangle gives three entries and the PrattBridge gives 23.

### Event line

```json
{"t":51034,"e":"snap","i":1,"v":1}
```

| Key | Meaning |
|---|---|
| `t` | time in ms |
| `e` | event name, from the table below |
| `i` | `Event::index`, **0-based** (member, sensor or 0) |
| `v` | `Event::value` (0 unless listed) |

| `e` | `EventType` | `i` | `v` |
|---|---|---|---|
| `boot` | `kEventBoot` | 0 | 0 |
| `touch` | `kEventTouch` | 0 | 0 |
| `rest` | `kEventRest` | 0 | 0 |
| `warning` | `kEventWarning` | member | 0 |
| `snap` | `kEventSnap` | member | `FailureMode`: 0 rupture (tension), 1 buckle (compression) |
| `collapse` | `kEventCollapse` | the member whose failure brought it down | 0 |
| `heal` | `kEventHealStart` | 0 | 1 if the structure had collapsed, else 0 |
| `healed` | `kEventHealed` | 0 | 0 |
| `fault` | `kEventFault` | 0 | 0 |
| `fault_cleared` | `kEventFaultCleared` | 0 | 0 |
| `sensor_lost` | `kEventSensorLost` | sensor | 0 |
| `sensor_back` | `kEventSensorBack` | sensor | 0 |
| `alarm` | `kEventAlarm` | 0 | 0 |
| `alarm_cleared` | `kEventAlarmCleared` | 0 | 0 |
| `tare` | `kEventTare` | 0 | 0 |
| `calibrated` | `kEventCalibrated` | sensor | 0 |

`boot` is raised inside `sculpture.begin()`, before `console.begin()` registers the console and while the stream is still off, so in practice it does not appear. `tare` and `calibrated` only appear if the sketch called `cells.reportTo(&sculpture.structure())`, as the examples do.

A `break 1` on the triangle with the stream on produces, for example:

```text
> break 1
{"t":61250,"e":"snap","i":0,"v":0}
snap!
{"t":61260,"e":"collapse","i":0,"v":0}
```

The `snap` event line comes before the `snap!` reply because the event is raised inside `Structure::snapMember()`; the collapse follows at the next `update()`.

### Things to know about the stream

- Command replies, the banner and `watch` lines share the port with the stream. A program should treat only lines that start with `{` as telemetry.
- The console prints through `TextPort::writeByte()`. With `StreamPort` that is `Stream::write()`, which on most Arduino cores waits when the transmit buffer is full. Keep the period long enough for the line to fit; a 23-member bridge line is several times longer than a triangle line.
- `t` is printed as a signed 32-bit number, so it turns negative after about 24.8 days of uptime.
- A non-finite force would be printed as `nan` or `inf`, which is not valid JSON. A reader should catch the parse error rather than stop.
- [CONTRIBUTING](../CONTRIBUTING.md#reporting-a-bug) asks for a few seconds of `stream 100` with a bug report.

## The `watch` output

`watch` prints one line every 400 ms with each load cell's calibrated force to three decimals, prefixed `+` for zero and positive readings, or `FAULT` for a cell that is not valid. Cells are numbered from 1; entries are separated by two spaces (there are two after the last one as well).

```text
1:+2.500  2:-0.045  3:FAULT
```

The values are those of `LoadCell::force()`: after the median-of-three spike filter and smoothing, in the units the cell is calibrated in. A cell reads 0 while it is taring. For raw counts, zero and scale use `status`.

## Reading it from a PC

A few lines of Python with [pyserial](https://pypi.org/project/pyserial/) (`pip install pyserial`). Change the port name: `/dev/ttyACM0` or `/dev/ttyUSB0` on Linux, `/dev/cu.usbmodem...` on macOS, `COM3` and so on on Windows.

```python
import json
import time

import serial  # pyserial

STATES = ["rest", "active", "collapsed", "healing", "fault"]
PHASES = ["ok", "warning", "critical", "snapped", "healing"]

with serial.Serial("/dev/ttyACM0", 115200, timeout=1) as port:
    time.sleep(2)               # many boards reset when the port opens
    port.reset_input_buffer()
    port.write(b"stream 100\n")
    while True:
        line = port.readline().decode("ascii", errors="replace").strip()
        if not line.startswith("{"):
            continue            # banner, command replies, watch lines
        try:
            msg = json.loads(line)
        except ValueError:
            continue            # e.g. a nan in a force
        if "e" in msg:
            print(f'{msg["t"]:>8} ms  event {msg["e"]} i={msg["i"]} v={msg["v"]}')
            continue
        busiest = max(range(len(msg["U"])), key=lambda m: msg["U"][m])
        print(f'{msg["t"]:>8} ms  {STATES[msg["s"]]:<9}'
              f'  M{busiest + 1} {msg["F"][busiest]:+.2f} lb {msg["U"][busiest]}%'
              f' {PHASES[msg["P"][busiest]]}'
              + ("  ALARM" if msg["a"] else ""))
```

To log for later instead, write every line that starts with `{` to a file unchanged; each line is a complete JSON document (the "JSON Lines" format). The serial monitor of the Arduino IDE must be closed while another program has the port open.
