# Troubleshooting

Symptoms, what in the firmware causes them, and the setting or command that fixes them. If you are bringing up a new build, work through [the first power-up](BRINGUP.md) first: most of these problems show up there one at a time.

Version 3 has not yet run on a physical sculpture, so this page is built from what the code does, not from field reports. If you meet a problem that is not here, or a fix that does not work, please open a [hardware report](../.github/ISSUE_TEMPLATE/hardware_report.md).

Console commands below need a sketch with the [serial console](SERIAL_CONSOLE.md) (115200 baud). Changes made on the console are lost at power-off unless you type `save`.

## Nothing lights up

| Cause | Fix |
|---|---|
| No power or no data on the strip | Run [SelfTest](BRINGUP.md#step-1-selftest): it drives the strip directly, without the library's light engine. Check the pin it prints after `pixels on`, the strip's input end, and the LED supply. |
| `strip.begin()` not called, or the strip not attached | The examples call `strip.begin()` in `setup()` and `sculpture.attachPixels(&pixels)`. |
| `begin()` failed | No boot sweep at power-up: the structure never started. See [begin() returns an error](#begin-returns-an-error). |
| The boot sweep covers the whole strip, but some or all members stay dark afterwards | Those LEDs belong to no member. `mapEvenly(members, pixelsPerMember)` or `mapMember(member, first, count)` assigns them; check the numbers against the strip length. |
| Brightness 0 | `bright 255`. A stored record can set it; see [Settings not kept](#settings-not-kept-after-power-off). |
| Current budget smaller than the number of LEDs | The limiter counts 1 mA per LED just for being on and scales the colours into what is left of the budget; a budget at or below the number of LEDs leaves nothing. `power <mA>` with a realistic value, or `power 0` for no limit (only with a supply that can take it). |
| Dark at rest by design | Legacy2021Hardware sets `restGlow = 0` and `attract = false`: its LEDs light only under load. |
| 3.3 V board driving a 5 V strip | See [WIRING.md](WIRING.md#33-v-boards) for the logic-level notes. |
| ESP32 strip on the wrong pin | The default data pin on an ESP32 is GPIO13 (`ITRUSS_PIN_PIXELS`), not 16 or 17, which carry the PSRAM on WROVER modules. SelfTest prints the pin after `pixels on`. Move the wire, or define the pin ([WIRING.md](WIRING.md#changing-a-pin)). |

## Wrong colours

The boot sweep at power-up is red, then green, then blue across the whole strip, then white. It tells wiring problems from palette questions.

| Symptom | Cause | Fix |
|---|---|---|
| The boot sweep shows the colours in the wrong order (green first, ...) | Strip colour order | Change `NEO_GRB` in the `Adafruit_NeoPixel` constructor of your sketch (for example to `NEO_RGB`). SelfTest's first test shows the same thing. |
| RGBW strip shows odd colours | Wrong pixel type | Use the strip's RGBW type in the constructor and `NeoPixelSink<Adafruit_NeoPixel> pixels(strip, 4)`, so the limiter scales 4 bytes per LED. |
| Boot sweep right, load colours not what you expected | Palette | `palette <0-3>`: 0 `kPaletteEmberIce` (default: red-hot tension, ice-blue compression), 1 `kPaletteClassic` (red / green, as in 2020 and 2021), 2 `kPaletteAmberAzure`, 3 `kPaletteNeon`. In ClassicTriangle a long press of the button steps through them. |
| The sketch sets a palette, but another one appears | A stored record | A record saved by a sketch with lights holds a palette, and `settings.load()` replaces the palette the sketch set before it. `palette <n>` and `save`, or `wipe`. |
| Plain LEDs (Legacy2021Hardware): wrong LED lights | Pin order | `LedPins` is `{red, green, blue}` per member. LEDs that light when the pin is LOW need `DiscreteLeds<N> leds(pins, true)`. |
| Tension shows the compression colour | Sign of the calibration | See [Tension and compression swapped](#tension-and-compression-swapped). |

## LEDs dim, or dimming on bright effects

`LightConfig::maxMilliamps` is a current budget for the whole strip; 0 means no limit. For every frame the engine estimates the current (20 mA per colour channel at full duty, `milliampsPerChannel`, plus 1 mA per LED) and scales the whole frame down when the estimate is over the budget. A full-white effect on a long strip is the first thing to be dimmed.

| Symptom | Fix |
|---|---|
| White effects (boot fade, collapse, snap flash) look dull, colours fine | That is the limiter. `status` shows `leds <mA>`; when it equals the budget, the frame was scaled. Raise the budget with `power <mA>` only as far as the 5 V supply can deliver, then `save`. |
| Everything dim | `bright <0-255>` (master brightness, default 255); the budget; a stored record ([below](#settings-not-kept-after-power-off)). |
| The limiter is off although the sketch sets it | A stored record replaced it: a sketch with lights saved a budget of 0 (no limit), for example after `power 0`. The Calibration sketch never stores a budget ([CALIBRATION.md](CALIBRATION.md#what-loading-replaces)). `power <mA>` and `save`. |
| Far end of the strip yellowish or dimmer, board resets on white | The supply or the wiring cannot carry the current. Lower the budget; fix the power wiring ([WIRING.md](WIRING.md)). |

The examples' budgets: 1500 mA (Minimal, ClassicTriangle, TwoCellTriangle), 800 mA (SimulatedDemo), 6000 mA (PrattBridge).

## Amber double-blink

Two short amber blinks every 2 s (on at 0-120 ms and 260-380 ms of each 2-second cycle, dim amber in between) mean a load cell is not delivering data. The fault sound (three low buzzes on a buzzer) plays when it happens.

### What makes a cell faulty

From [`LoadCell.cpp`](../src/itruss/drivers/LoadCell.cpp) and [`Hx711Bank.cpp`](../src/itruss/drivers/Hx711Bank.cpp):

| Fault | `status` shows | Triggered by | Usual cause |
|---|---|---|---|
| missing | `FAULT 1` | the HX711 has not signalled "data ready" for 600 ms (`Hx711Bank::setTimeoutMs()`) | no power to the amplifier, DOUT not connected (its pin has a pull-up, so an open wire reads as "never ready"), SCK not connected |
| railed | `FAULT 2` | 4 readings in a row at the end of the ADC range | bridge open, shorted or grossly overloaded; load cell wires on the wrong terminals |
| frozen | `FAULT 3` | 12 repeats of exactly the same reading in a row | the amplifier answers but sees no bridge |

A faulty cell reads 0, and the fault clears by itself; nothing needs resetting. A railed or frozen cell recovers with its first good reading. A missing one recovers once its amplifier has delivered three conversions in a row, each less than 250 ms after the last. Amplifiers on a shared clock are read together. Before an amplifier has started delivering, the others wait for it for up to the 600 ms timeout, so that a chip still settling after power-up is not called late. Once it has started, one that falls more than 250 ms behind is no longer waited for, so it holds the others up for 250 ms at most, and one with a loose wire, which answers only now and then, drops out and is reported instead of slowing them down. A tare that a fault cuts short is abandoned, and a tare asked for while the cell is out is not kept for later: the cell keeps its old zero. Only a cell that has not been tared since power-up gets its first tare when it comes back ([CALIBRATION.md](CALIBRATION.md#tare)).

### What the sculpture does about it

| Mode | Behaviour |
|---|---|
| Direct mode (Minimal, ClassicTriangle) | Only the member of that cell blinks; it shows no force. The others keep working. `status` adds `SENSOR FAULT` to the member's line; the LCD row of that member reads `NO SIGNAL`. The structure does not enter its fault state. |
| Model mode, the remaining cells still determine the loads | The estimator is rebuilt without the cell and the sculpture carries on. Only the fault sound and the `sensor_lost` event tell you; no LED blinks. |
| Model mode, they do not | The structure enters `kStateFault`: every member blinks, all member forces are shown as zero, the LCD shows `SENSOR FAULT` / `check wiring`. Nothing snaps and nothing heals by itself meanwhile: `break` is refused, and `heal` mends broken members without the show. When the cell is back (`kEventFaultCleared`) the structure goes back by itself to rest if nothing was broken, otherwise to showing its snapped members, or its collapse if what is left cannot stand, and heals from there as usual. |

With as many cells as load points (TwoCellTriangle: 2 and 2, PrattBridge: 5 and 5) every cell is needed, so losing any one is a fault. Legacy2021Hardware has three cells for two load points; see the note in [BRINGUP.md](BRINGUP.md#step-5-the-real-sketch) on which one it can lose.

**Fix**: `watch` shows which cell says `FAULT`; SelfTest's load cell test prints a message per cell (`NO DATA`, `railed`, `frozen`). Check that cell's connector, cable and amplifier power.

## LCD messages

From [`StatusDisplay.cpp`](../src/itruss/app/StatusDisplay.cpp), most important first:

| Display | Meaning |
|---|---|
| `!! TOO MUCH !!` / `ease off` | A load cell is near its real rating: [the alarm](#red-and-white-alarm). Shown over everything else. |
| `SENSOR FAULT` / `check wiring` | Model mode: the remaining cells cannot determine the loads ([above](#amber-double-blink)). |
| `** COLLAPSE **` / `let go to reset` | Collapsed; it heals once nobody is pushing ([It never heals](#it-never-heals)). |
| `re-welding...` | Healing. |
| `Truss sculpture` / `push or pull me!` | At rest, nothing broken. |
| `M03 T 12.3lb 87%` | Member 3, tension (`C` compression, `-` below 0.05), force, utilization of its capacity (capped at 999 %). |
| `M07 * SNAPPED *` / `M07 * BUCKLED *` | Member 7 has failed, in tension or in compression. |
| `M02 NO SIGNAL` | Direct mode: that member's cell is not delivering data. |

With more than two members the two rows show the two busiest members (snapped ones first), re-picked once a second and kept in member order. A faulty member in direct mode is only on screen while it is one of those two. The unit after the number is `lb` unless the sketch calls `setUnit()`.

## Red and white alarm

The whole strip alternating red and white (1.4 times a second), the alarm sound every 0.7 s, and `!! TOO MUCH !!` on the LCD: some load cell has reached 90 % of its rated capacity. It stops when the force falls below 80 %.

| Cause | Fix |
|---|---|
| Real overload | Take the load off. This is the hardware protection, not a virtual failure. |
| Calibration far too sensitive (scale too small), so the cell reads more than the real force | Recalibrate ([CALIBRATION.md](CALIBRATION.md)); check with a known weight. |
| Rating in the wrong unit | `setRatedCapacityAll()` takes the rating in the calibration unit: pounds in the examples (`kCellRatingPounds`; PrattBridge: 110 lb for 50 kg cells). |

The alarm only exists where the sketch sets a rating: ClassicTriangle ships with `kCellRatingPounds = 0.0f` (unknown, no alarm), PrattBridge with 110. It watches the real cells whatever drives the show, so it also goes off while a demo or injected loads are playing. A sketch can raise it for reasons of its own (a tilt switch, a supervisor's button) with `sculpture.structure().setAlarm(true)`; it then stays on until the sketch clears it. A faulty cell reads 0 and cannot raise it; a missing cell also clears its own overload flag, but a cell that goes railed or frozen while overloaded keeps the flag, so the alarm stays on until it delivers good readings below 80 % again.

## begin() returns an error

`Structure::begin()` (model mode) and `beginDirect()` (direct mode) return a `ConfigError`. The examples do not check it; their console prints it in words in the banner (`Interactive Truss 3.0.0 | members 3 sensors 2 | ok`). On a board without the console, print it yourself:

```cpp
const ConfigError error = sculpture.begin(millis());
if (error != kConfigOk) {
  Serial.print(F("begin() failed: "));
  Serial.println((int)error);
}
```

While `begin()` has failed the structure does nothing: no boot sweep, no boot sound, no response to load.

| Value | Banner text | Cause | Fix |
|---|---|---|---|
| `kConfigOk` (0) | `ok` | | |
| `kConfigNotStarted` (1) | `begin() has not been called` | the console was started before the structure | call `console.begin()` after `sculpture.begin()` |
| `kConfigEmpty` (2) | `nothing to solve: no members, or no free joint` | the truss has no members (the preset call was left out, or its arguments made no sense), every joint is held by a support so nothing can move, or `beginDirect(0, ...)` | check the preset call and its return value ([`Presets.h`](../src/itruss/core/Presets.h)) and the supports |
| `kConfigUnstable` (3) | `truss is a mechanism: check supports and bracing` | fewer than three support restraints, fewer bars and restraints together than twice the number of joints, or a stiffness matrix that cannot be factorised: the truss as described can move | check the supports (`pin()`, `roller()`) and the members. Member rigidities up to 100 to 1 are tested and safe. Beyond that the solver starts to take some of the largest bridges for mechanisms when they are not (2 wrong verdicts at 150 to 1 and 8 at 300 to 1, all on 30-panel trusses; at 1000 to 1, some bridges of 20 to 30 panels): an intact truss then gets this error, and one that has lost a member would collapse when it should stand. A mechanism was never taken for a structure |
| `kConfigUnobservable` (4) | `sensors cannot resolve the load points` | the sensors cannot tell the load points apart (fewer cells than load points, or cells that respond identically) | add or move sensors; [THEORY.md](THEORY.md#from-sensors-to-loads) explains the rule |
| `kConfigNoMemory` (5) | `Sculpture<> sizes too small for this truss` | a joint, member or load point did not fit (a preset found the storage too small for the truss it was asked for), the solver or estimator workspace is too small, or `beginDirect()` was asked for more members than the template holds. The solver stops at 120 joints | raise the `Sculpture<Joints, Members, Loads, Sensors>` arguments; [`Presets.h`](../src/itruss/core/Presets.h) says what each preset needs |
| `kConfigBadSensor` (6) | `a sensor names a member or load point that does not exist` | an `addMemberSensor()` or `addLoadSensor()` index beyond the truss | check the sensor calls against the members and load points of the truss |

## The sketch is too big

Measured with avr-gcc 7.3.0 and the official core's flags; the Arduino IDE's own toolchain may differ by a few hundred bytes ([BOARDS.md](BOARDS.md#measured-sizes) has the full table):

| Sketch | Uno (32256 B) | Nano (30720 B) | Leonardo / Micro (28672 B) |
|---|---|---|---|
| Minimal | 24500 B, 75 % | 79 % | 27504 B, 95 % |
| ClassicTriangle | 25940 B, 80 % | 84 % | 28278 B, 98 % (without stored settings) |
| TwoCellTriangle | 31434 B, 97 % | does not fit: 714 bytes over | does not fit: 34438 B, 5766 bytes over |
| SimulatedDemo | 23298 B, 72 % | 75 % | 26302 B, 91 % |
| Calibration | 20746 B, 64 % | 67 % | 22974 B, 80 % |
| SelfTest | 13514 B, 41 % | 43 % | 15554 B, 54 % |

The Nano and the Leonardo therefore take the lean set of examples (all of the above but TwoCellTriangle); the Uno takes TwoCellTriangle as well.

| Problem | Fix |
|---|---|
| TwoCellTriangle on a Nano, Leonardo or Micro | Model mode needs the solver: 31434 B on an Uno or Nano, 714 bytes more than a Nano leaves for sketches, and 34438 B on a Leonardo, 5766 bytes more than it has room for. Use direct mode (ClassicTriangle, with a cell in every member), an Uno, or a bigger board. |
| ClassicTriangle on a Leonardo or Micro, close to full | It already leaves out stored settings there (`USE_SETTINGS` 0), and fits with 394 bytes to spare. Keep the buzzer on Timer 1: with `ITRUSS_BUZZER_USE_TONE` the sketch is 29434 B, 762 bytes too big. Calibrate with the Calibration sketch and copy the scales into the sketch ([CALIBRATION.md](CALIBRATION.md#boards-without-eeprom)); keep additions small, or use an Uno. |
| A sketch of your own on an Uno, Nano or Leonardo | Direct mode (`DirectSculpture`) leaves the solver out entirely. The console needs about 12 to 13 KB of flash: keep `USE_CONSOLE` at 0, which is already the default on Uno, Nano and Leonardo (`ITRUSS_BOARD_BIG` 0), and calibrate with the separate Calibration sketch. Keep the buzzer on pin 9 with `Buzzer<9>`: Timer 1 makes the tone, with 1044 bytes less flash than `tone()` on an Uno and 1156 on a Leonardo. Reading stored settings back costs about 670 bytes in ClassicTriangle ([BOARDS.md](BOARDS.md#saving-flash)). |
| `This board's profile has fewer load-cell data pins than the sketch needs: define ITRUSS_PIN_HX_DATA with your own pins, or use fewer cells` | The sketch wants more cells than the board profile has data pins: six on most boards, five on an ESP32-C3, three on an ESP8266 (PrattBridge, with five cells, stops this way on an ESP8266). Define `ITRUSS_PIN_HX_DATA` with enough free pins before the `#include` ([WIRING.md](WIRING.md#changing-a-pin)), or lower `kCells`. |
| `PrattBridge needs more RAM than an Uno/Nano has. Try ClassicTriangle on this board.` | The bridge needs a big board (on a Mega 2560 it uses 4281 of 8192 bytes of static RAM). |
| `Legacy2021Hardware uses the pin numbers of an Arduino Mega 2560.` | That sketch only builds for the Mega. |

## Readings drift or do not return to zero

| Cause | Fix |
|---|---|
| Someone touched the sculpture during the power-up tare | Every example with load cells except Calibration tares at the end of `setup()`. Tare again with hands off: the button's short press (ClassicTriangle, TwoCellTriangle, PrattBridge, Legacy2021Hardware) or `tare`. |
| A cell that was unplugged at power-up | It gets its first tare when it starts delivering. If someone was touching the sculpture then, tare again. |
| A tare while a cell was out | A tare asked for while a cell is missing, railed or frozen is not kept for later: a cell that was tared before keeps its old zero. Tare again once it delivers. |
| Slow thermal drift | Zero tracking: `cells.setZeroTrackingAll(window, holdMs)` moves a cell's zero towards readings that stay below `window` for `holdMs` (default 4000 ms), with a time constant of 60 s. Off by default; ClassicTriangle uses 0.05 lb, PrattBridge 0.1, Legacy2021Hardware 0.03. Make the window larger than the drift and smaller than the lightest touch you want to show. |
| Drift larger than zero tracking follows | Zero tracking never moves the zero more than four windows from where the last tare put it ([CALIBRATION.md](CALIBRATION.md#zero-tracking)). Tare again. |
| Electronics still warming up | Amplifiers and cells drift as they warm up. Tare again once they have been on for a while, or rely on zero tracking. |
| The mounting does not spring back fully | Not a firmware matter. Zero tracking hides small residuals; large ones need the mechanics fixed. |

A residual force also keeps the structure from counting as "hands off", which stops it returning to rest and stops it healing ([It never heals](#it-never-heals)).

## Tension and compression swapped

Tension reads positive and compression negative in this firmware. Whether a cell's counts rise or fall when stretched depends on how it is mounted and wired; the sign of its scale corrects for that.

| Cause | Fix |
|---|---|
| One cell mounted the other way round, running on the positive starting scale (`setCalibrationAll(27470.0f)`) | Calibrate it with `cal <n> <force>`, using a negative force for compression; the sign of the scale follows. Or flip it: `scale <n> -<counts>` (for example `scale 2 -27470`). Then `save`. In code: `cells.cell(1).setCalibration(-27470.0f, 0)`. |
| A force typed with the wrong sign during calibration | Redo `cal` for that cell. A squeezed member takes a negative force. |
| Model mode: cells connected in a different order from the `addMemberSensor()` / `addLoadSensor()` calls | Not just the sign but all forces come out wrong. Press one member at a time and check with `status` which cell responds; reorder the DOUT wires or the calls. |
| Expecting the 2021 colours | The default palette is `kPaletteEmberIce`: red for tension, blue for compression. `palette 1` is red / green. |

## Members snap too easily, or never

A member snaps when its utilization (force over its capacity) stays above 1.0 for `snapDwellMs` (150 ms), or at once above `instantSnapRatio` (1.30).

| Symptom | Cause | Fix |
|---|---|---|
| Snaps at a light push | Capacities too low | Direct mode: `sculpture.setCapacityAll(tension, compression)`; model mode: `sculpture.truss().setCapacityAll(...)` or `setCapacityBySlenderness(...)`. To try values, `limit <tension> [compression]` on the console (not stored: put the result into the sketch). |
| Snaps on a knock | Short spikes over the limit | Raise `sculpture.behavior().snapDwellMs`. |
| Snaps although the force looks moderate | Calibration too sensitive | Check a cell against a known weight. |
| Never snaps | Snapping switched off | `snap on` (a stored record can have it off), then `save`. In code: `behavior().snapEnabled`. |
| Never snaps, and members stay at their resting glow under load | No capacity set | Without a capacity a member's utilization is 0: it neither lights up with load nor snaps. Set capacities as above. |
| Never snaps | Capacities higher than anyone can push | Lower them; `status` shows each member's utilization in percent. |
| Snaps but never collapses (direct mode) | Direct mode has no model to say when the structure is gone | `behavior().directCollapseCount`: the number of snaps that counts as a collapse (0 = never; the triangle examples use 1). |
| No snap right after a heal | By design: no new snaps during the heal and for 600 ms after it. | |
| `break <n>` answers `not now: already broken, or the structure is down or healing` | The member is already broken, or the structure is collapsed, healing or in a sensor fault | Wait for the heal, or `heal` first. During a sensor fault, fix the cell ([Amber double-blink](#amber-double-blink)). |

## It never heals

| Cause | Fix |
|---|---|
| `behavior().autoHeal` is `false` | Heal by hand: `heal` on the console, a long press in PrattBridge, or `sculpture.structure().heal(millis())`. |
| The structure never counts as quiet | Healing starts after `healDelayMs` (2500 ms) of quiet, and a collapse is shown for at least 2.5 s. "Quiet" means the largest load (model mode) or cell reading (direct mode) is below `quietForce`. With `behavior().quietForce` at 0 (default) that is 4 % of the smallest member capacity (0.48 lb for the 12 lb triangles). A residual reading above it, from a bad tare or drift, keeps it broken. Tare, switch on zero tracking, or set `behavior().quietForce` explicitly. |
| Capacities changed after `begin()` | The automatic `quietForce` follows the weakest member. `limit` on the console and `setDirectCapacity()` update it; after changing capacities through `sculpture.truss()` in the sketch, call `sculpture.structure().capacitiesChanged()`. |
| A sensor fault | Nothing heals by itself while the structure is in its fault state. `heal` mends the members without the show, and the fault stays on show until the cell is back ([Amber double-blink](#amber-double-blink)). |
| A weight is still hanging on it | Take it off; healing waits for "hands off". |
| `healDelayMs` set very long | Lower it. |

## Too many creaks, or too few

Creaks start when the busiest intact member is above 30 % of its capacity, and come faster when the load changes ([BEHAVIOUR.md](BEHAVIOUR.md#creaking)).

| Fix | How |
|---|---|
| Fewer, more, none | `sculpture.sound().config().creakDensity`: 0 = none, 128 = default, 255 = very talkative. There is no console command for it. |
| The sketch's value is ignored | It is part of the stored record: if a sketch with sound saved one, `settings.load()` replaces a value set before it. Set it after `load()`, then `save` once. |
| DFPlayer creaks sparse | The DFPlayer plays one file at a time: creaks are skipped while anything else plays and are at least `creakGapMs` (1100 ms) apart. |
| No creaks at light loads | Expected below 30 % utilization. |

## Buzzer silent, or Servo and PWM misbehaving

On an Uno, Nano, Pro Mini, Leonardo or Micro with the buzzer on pin 9, and on a Mega with it on pin 11 (the profiles' defaults), `Buzzer<pin>` makes the tone with Timer 1 in hardware. It borrows the timer for each tone and puts it back in the rests between notes and when the sound ends ([WIRING.md](WIRING.md#buzzer)).

| Symptom | Cause | Fix |
|---|---|---|
| No sound at all | Wiring, or the sound switched off | Run [SelfTest](BRINGUP.md#step-1-selftest): it plays every sound and prints the buzzer pin after `buzzer on`. A piezo goes directly between the pin and GND, a speaker only through a transistor. `sound on` (and `save`) if a stored record switched sound off. |
| A Servo jitters or stops while a sound plays, or the sound goes wrong once a Servo is attached | On an Uno, Nano or Leonardo the Servo library also uses Timer 1; the two cannot share it. On a Mega it uses Timer 5 for its first 12 servos and Timer 1 only from the 13th | Define `ITRUSS_BUZZER_USE_TONE` before including the library, so that the buzzer uses `tone()` and its timer (Timer 2, or Timer 3 on a Leonardo or Micro), or move the buzzer to another pin (`Buzzer<pin>` then uses `tone()` by itself). On a Mega, keep to 12 servos. |
| `analogWrite()` on pin 10 (Uno, Nano, Leonardo) or 12 (Mega) stops while a tone sounds | That pin takes its PWM from Timer 1 | As above, or move the PWM output to a pin on another timer. |
| The tone stutters while the LED strip is written | The buzzer runs on `tone()`, which is driven by an interrupt routine, and the strip library holds interrupts off on AVR boards | Put the buzzer on Timer 1's pin (9, or 11 on a Mega) without `ITRUSS_BUZZER_USE_TONE`. |
| `Buzzer<pin>` does not compile with a pin chosen at run time | `Buzzer<pin>` needs the pin when the sketch is compiled | Use `BuzzerAudio buzzer(pin)`, which always uses `tone()`. |

## DFPlayer silent

The DFPlayer driver follows the module's published frame format and is covered by unit tests, but has not yet been run against a physical module. Check these first, then report what you find.

| Cause | Fix |
|---|---|
| The buzzer is selected | PrattBridge uses the DFPlayer only with `USE_DFPLAYER` set to 1. |
| Wiring | Board TX, through a 1 kOhm resistor, to the module's RX. In PrattBridge the port is `DFPLAYER_PORT`, `Serial1` by default; on the ESP32 family its TX is `ITRUSS_PIN_DF_TX` (4 on an ESP32, 13 on an ESP32-S3, 2 on an ESP32-C3, [WIRING.md](WIRING.md#dfplayer-mini)). The driver never listens to the module, so its TX can stay unconnected. |
| Port speed and pins | `DFPLAYER_PORT.begin(9600)` before `audio.begin(...)`, as in PrattBridge. On the ESP32 family PrattBridge passes the profile's pins: `DFPLAYER_PORT.begin(9600, SERIAL_8N1, ITRUSS_PIN_DF_RX, ITRUSS_PIN_DF_TX)`. Without them `Serial1` would use the core's defaults: the flash pins on core 2.x, pins the profile already uses on 3.x. |
| Card layout | FAT32; the files in a folder `/mp3` at the root of the card, named `0001.mp3` to `0011.mp3` ([SOUND.md](SOUND.md#putting-it-on-a-dfplayer)). The track number is the `SoundId`. |
| Expecting sound at once | `begin(volume, nowMs)` sends nothing for 1.5 s while the module indexes the card, then one command every 60 ms (the module drops commands that arrive closer together): select the SD card, set the volume, then play. The two set-up commands always go out first and are never lost, whatever was asked for meanwhile. |
| Volume | `begin(volume, ...)` and `setVolume()`, 0 to 30. PrattBridge uses 24. |
| Sound switched off | `sound on`, then `save`; the flag is part of the stored record. |
| A sound is skipped | One file at a time, and one sound waiting to be sent. A sound at least as important as the one playing (or waiting) replaces it at once; a less important one is dropped; the same sound is not restarted while it plays. From most to least important: alarm; collapse; snap, buckle and fault; boot and heal; touch, warning and tare; creaks. Creaks never interrupt anything and are at least `creakGapMs` (1100 ms) apart. |

## The console does not answer

| Cause | Fix |
|---|---|
| Wrong baud rate | 115200 in every example that opens the serial port (`Serial.begin(115200)`). |
| No console in this build | Minimal, SimulatedDemo and SelfTest have none. ClassicTriangle and TwoCellTriangle build it only where `ITRUSS_BOARD_BIG` is 1, so not on Uno, Nano or Leonardo; set `USE_CONSOLE` to 1 at the top of the sketch if the flash allows (it needs about 12 KB in ClassicTriangle, 13 KB in TwoCellTriangle). |
| Line ending set to "No line ending" | A command runs when a carriage return or a line feed arrives. Use Newline, Carriage return or Both NL & CR. |
| The line is too long | The console keeps the first 39 characters of a line and drops the rest; what is left is run as the command. |
| A typo | `unknown command - type 'help'`. Commands are case-insensitive; backspace works. |
| A number with a fraction where a whole one is wanted | Member and cell numbers and the values of `stream`, `palette`, `bright` and `power` must be whole: `break 1.5` gets the usage line, `power 1500.5` leaves the budget as it was. |
| Characters lost on an AVR with a long LED strip | While the strip is being written, interrupts are off (30 microseconds per LED: about 7 ms a frame for 230 LEDs) and the UART buffers only two bytes, so a line typed at that moment can lose characters. It then comes back as `unknown command - type 'help'`, as a usage line, or with a different value from the one you typed (`power 150 mA` after `power 1500`). Check the reply and type the command again ([BOARDS.md](BOARDS.md#interrupts-and-timing)). |
| The banner never appeared | On boards with native USB (Leonardo, ESP32-S3, ...) only SelfTest and Calibration wait for the serial monitor. Type `help`. |
| The screen is flooded | `stream 0` stops the telemetry, `watch off` the live readings. |
| A sketch of your own | `console.update(now)` has to be called on every pass of `loop()`, and `console.begin()` once in `setup()`. |

## Telemetry slower than asked

The telemetry stream does not hold the sketch up while the serial port catches up: it sends a line a piece at a time while the port's send buffer has room, and starts a new line only when the last one has gone ([SERIAL_CONSOLE.md](SERIAL_CONSOLE.md#things-to-know-about-the-stream)).

| Cause | Fix |
|---|---|
| The line takes longer to send than the period | Expected: the port sets the pace. The 23-member bridge's line is about 300 bytes, about 26 ms at 115200 baud, so `stream 20` gives fewer lines there. Ask for a longer period (`stream 100` is plenty for a log) and go by the time stamps `t`. |
| A period below 20 ms | The console raises it to 20 ms: 50 lines a second at most. `stream` alone reports the period in use. |
| Commands, `watch` lines and events in between | They are written at once, and each first finishes the telemetry line in progress. With `watch` on as well, switch it off with `watch off`. |
| The lights stutter while the stream runs, on a `SoftwareSerial` port or a Pico's `Serial1` | A stream that cannot report its free buffer space (one that never reports room for 32 bytes) gets each line in one go, and the sketch waits while it goes out. Use a hardware serial port, or a longer period. |

## Settings not kept after power-off

What is stored: each cell's scale and zero, palette, brightness, LED current budget, the snap, sound, flow and attract switches, and the creak density ([CALIBRATION.md](CALIBRATION.md#where-calibration-is-stored)). Member capacities are not. A sketch stores only the parts it has objects for and keeps the others as they were: the Calibration sketch stores the calibration and nothing else.

| Cause | Fix |
|---|---|
| Not saved | `save` on the console. A button palette change in ClassicTriangle is not saved by itself. Legacy2021Hardware saves after its long-press calibration only if every cell saw the weight (green flash; red means nothing was stored). |
| `save` answers `NOT saved: no working storage on this board` | `save` could not store the record: the memory refused it, or it did not read back intact. On SAMD and mbed boards there is no EEPROM (see "Board without EEPROM" below). On the ESP32, ESP8266 and RP2040, which emulate the EEPROM in flash, `save` also goes by the result of `EEPROM.commit()`: check that `storage.begin()` runs in `setup()` before `load()` and `save()`, and that the record fits in the bytes it reserves (256 by default). On any board, something else may be writing to the same bytes, or the memory may be failing. A sketch with more than 30 load cells cannot save at all (`Settings::kMaxCells`); `save` then says so: `NOT saved: a record holds 30 load cells at most`. |
| The sketch does not load settings | Minimal and SimulatedDemo never call `settings.load()`. TwoCellTriangle calls it only where it has its console (not on an Uno), and ClassicTriangle not on a Leonardo or Micro (`USE_SETTINGS` 0). A console without a settings store answers `save`, `load` and `wipe` with `this sketch keeps no settings`. Put the values into the sketch ([CALIBRATION.md](CALIBRATION.md#boards-without-eeprom)). |
| Board without EEPROM | SAMD (Zero, MKR, Nano 33 IoT) and mbed boards (Nano 33 BLE, the Arduino-mbed Pico core) have `ITRUSS_HAS_EEPROM` 0. There `save` replies `NOT saved: no working storage on this board`, and `load` replies `nothing valid stored`. Put the values into the sketch. |
| Saved for a different number of cells | A record with calibration is only accepted by a sketch with the same number of cells; otherwise nothing at all is loaded from it. Set `kCells` in the Calibration sketch to match. `load` replies `nothing valid stored`. |
| Damaged record | A CRC or version mismatch makes `load()` ignore the record; the sketch's own values apply. There is one copy only: a reset or power cut while `save` runs can leave it damaged. Save again, or type the scales you noted from `status` back with `scale <n> <counts>` and `save`. |
| Saved by the first development build | Records of version 1 are ignored. Calibrate again and `save`. |
| The zero is not what was saved | Every example except Calibration tares at power-up, which replaces the stored zero. Only the scale carries over, by design. |
| The sketch's own values win | The sketch sets something after `settings.load()`, which then overrides the stored value. |
| ESP32, ESP8266, RP2040 | The EEPROM is emulated in flash: `storage.begin()` must run in `setup()` before `load()` or `save()`. The examples do this. |
| Something else uses the EEPROM | `Settings settings(storage, baseAddress)` moves the record; it needs `Settings::size(cells)` bytes (38 for three cells) from there. On the ESP32, ESP8266 and RP2040 those bytes must lie inside what `storage.begin(size)` reserves (256 by default). |

## Flicker

| Symptom | Cause | Fix |
|---|---|---|
| The whole LCD flickers | Something clears or rewrites it. `StatusDisplay` never clears the screen; it rewrites only characters that changed, at most every 200 ms. | Remove `lcd.clear()` and other prints to the LCD from the sketch. |
| The last digit on the LCD keeps changing | Noise in the force | `statusDisplay.setRefreshMs(500)`, or more smoothing: `cells.setSmoothingAll(alpha)` with a smaller alpha (default 0.5), or `behavior().smoothingMs` (default 70). |
| The two LCD rows switch members | The two busiest members are re-picked once a second | Expected when two members carry similar loads. |
| Plain LEDs shimmer (Legacy2021Hardware) | Pins without hardware PWM (30-38 on the Mega) are dimmed in software by `leds.service()`. It keeps the average brightness right whatever the timing, but it can only switch a pin between passes of `loop()`, so at very low brightness a long pass shows as a shimmer. | Call `leds.service()` on every pass of `loop()`, keep `loop()` free of delays, or move the LEDs to PWM pins (with the 2021 wiring only 44 and 45 are free). |
