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
| 3.3 V board driving a 5 V strip | See [BOARDS.md](BOARDS.md) for the logic-level notes. |

## Wrong colours

The boot sweep at power-up is red, then green, then blue across the whole strip, then white. It tells wiring problems from palette questions.

| Symptom | Cause | Fix |
|---|---|---|
| The boot sweep shows the colours in the wrong order (green first, ...) | Strip colour order | Change `NEO_GRB` in the `Adafruit_NeoPixel` constructor of your sketch (for example to `NEO_RGB`). SelfTest's first test shows the same thing. |
| RGBW strip shows odd colours | Wrong pixel type | Use the strip's RGBW type in the constructor and `NeoPixelSink<Adafruit_NeoPixel> pixels(strip, 4)`, so the limiter scales 4 bytes per LED. |
| Boot sweep right, load colours not what you expected | Palette | `palette <0-3>`: 0 `kPaletteEmberIce` (default: red-hot tension, ice-blue compression), 1 `kPaletteClassic` (red / green, as in 2020 and 2021), 2 `kPaletteAmberAzure`, 3 `kPaletteNeon`. In ClassicTriangle a long press of the button steps through them. |
| The sketch sets a palette, but another one appears | A stored record | `settings.load()` replaces the palette the sketch set before it. `palette <n>` and `save`, or `wipe`. |
| Plain LEDs (Legacy2021Hardware): wrong LED lights | Pin order | `LedPins` is `{red, green, blue}` per member. LEDs that light when the pin is LOW need `DiscreteLeds<N> leds(pins, true)`. |
| Tension shows the compression colour | Sign of the calibration | See [Tension and compression swapped](#tension-and-compression-swapped). |

## LEDs dim, or dimming on bright effects

`LightConfig::maxMilliamps` is a current budget for the whole strip; 0 means no limit. For every frame the engine estimates the current (20 mA per colour channel at full duty, `milliampsPerChannel`, plus 1 mA per LED) and scales the whole frame down when the estimate is over the budget. A full-white effect on a long strip is the first thing to be dimmed.

| Symptom | Fix |
|---|---|
| White effects (boot fade, collapse, snap flash) look dull, colours fine | That is the limiter. `status` shows `leds <mA>`; when it equals the budget, the frame was scaled. Raise the budget with `power <mA>` only as far as the 5 V supply can deliver, then `save`. |
| Everything dim | `bright <0-255>` (master brightness, default 255); the budget; a stored record ([below](#settings-not-kept-after-power-off)). |
| The limiter is off although the sketch sets it | A stored record replaced it. The Calibration sketch saves a budget of 0 (no limit); see [CALIBRATION.md](CALIBRATION.md#what-loading-replaces). `power <mA>` and `save`. |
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

A faulty cell reads 0. The first good reading clears the fault by itself; nothing needs resetting. Amplifiers on a shared clock are read together; one that stops answering holds the others up only until it times out (600 ms), after which they carry on without it.

### What the sculpture does about it

| Mode | Behaviour |
|---|---|
| Direct mode (Minimal, ClassicTriangle) | Only the member of that cell blinks; it shows no force. The others keep working. `status` adds `SENSOR FAULT` to the member's line; the LCD row of that member reads `NO SIGNAL`. The structure does not enter its fault state. |
| Model mode, the remaining cells still determine the loads | The estimator is rebuilt without the cell and the sculpture carries on. Only the fault sound and the `sensor_lost` event tell you; no LED blinks. |
| Model mode, they do not | The structure enters `kStateFault`: every member blinks, all member forces are shown as zero, the LCD shows `SENSOR FAULT` / `check wiring`. It returns to rest by itself when the cell is back (`kEventFaultCleared`). |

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

The alarm only exists where the sketch sets a rating: ClassicTriangle ships with `kCellRatingPounds = 0.0f` (unknown, no alarm), PrattBridge with 110. A faulty cell reads 0 and cannot raise it; a missing cell also clears its own overload flag, but a cell that goes railed or frozen while overloaded keeps the flag, so the alarm stays on until it delivers good readings below 80 % again.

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
| `kConfigEmpty` (2) | `no members defined` | the truss has no members (a preset call failed or was left out), or `beginDirect(0, ...)` | check the preset's return value and the `Sculpture<>` sizes it needs (see [`Presets.h`](../src/itruss/core/Presets.h)) |
| `kConfigUnstable` (3) | `truss is a mechanism: check supports and bracing` | fewer than three restraints, or the stiffness matrix cannot be solved: the truss as described can move | check the supports (`pin()`, `roller()`) and the members |
| `kConfigUnobservable` (4) | `sensors cannot resolve the load points` | a sensor refers to a member or load point that does not exist, or the sensors cannot tell the load points apart (fewer cells than load points, or cells that respond identically) | add or move sensors; [THEORY.md](THEORY.md#from-sensors-to-loads) explains the rule |
| `kConfigNoMemory` (5) | `Sculpture<> sizes too small for this truss` | the solver or estimator workspace is too small, or `beginDirect()` was asked for more members than the template holds | raise the `Sculpture<Joints, Members, Loads, Sensors>` arguments |

## The sketch is too big

Measured with avr-gcc ([BOARDS.md](BOARDS.md) has the full table):

| Sketch | Uno (32256 B) | Leonardo / Micro (28672 B) |
|---|---|---|
| Minimal | 23194 B, 71 % | |
| ClassicTriangle | 24654 B, 76 % | 27778 B, 96 % |
| TwoCellTriangle | 29800 B, 92 % | does not fit: 156 bytes over |
| SimulatedDemo | 22496 B, 69 % | 25620 B, 89 % |
| Calibration | 18986 B, 58 % | 21214 B |
| SelfTest | 13740 B, 42 % | 15896 B |

On a Nano with the old bootloader (30720 B), ClassicTriangle uses 80 % and TwoCellTriangle 97 %.

| Problem | Fix |
|---|---|
| TwoCellTriangle on a Leonardo or Micro | Model mode needs the solver. Use direct mode (ClassicTriangle, with a cell in every member) or a bigger board. |
| A sketch of your own on an Uno | Direct mode (`DirectSculpture`) leaves the solver out entirely. The console needs about 9 KB of flash: keep `USE_CONSOLE` at 0, which is already the default on Uno, Nano and Leonardo (`ITRUSS_BOARD_BIG` 0), and calibrate with the separate Calibration sketch. |
| `PrattBridge needs more RAM than an Uno/Nano has. Try ClassicTriangle on this board.` | The bridge needs a big board (on a Mega 2560 it uses 4210 of 8192 bytes of RAM). |
| `Legacy2021Hardware uses the pin numbers of an Arduino Mega 2560.` | That sketch only builds for the Mega. |

## Readings drift or do not return to zero

| Cause | Fix |
|---|---|
| Someone touched the sculpture during the power-up tare | Every example with load cells except Calibration tares at the end of `setup()`. Tare again with hands off: the button's short press (ClassicTriangle, TwoCellTriangle, PrattBridge, Legacy2021Hardware) or `tare`. |
| Slow thermal drift | Zero tracking: `cells.setZeroTrackingAll(window, holdMs)` moves a cell's zero towards readings that stay below `window` for `holdMs` (default 4000 ms). Off by default; ClassicTriangle uses 0.05 lb, PrattBridge 0.1, Legacy2021Hardware 0.03. Make the window larger than the drift and smaller than the lightest touch you want to show. |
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

## It never heals

| Cause | Fix |
|---|---|
| `behavior().autoHeal` is `false` | Heal by hand: `heal` on the console, a long press in PrattBridge, or `sculpture.structure().heal(millis())`. |
| The structure never counts as quiet | Healing starts after `healDelayMs` (2500 ms) of quiet, and a collapse is shown for at least 2.5 s. "Quiet" means the largest load (model mode) or cell reading (direct mode) is below `quietForce`. With `behavior().quietForce` at 0 (default) that is 4 % of the smallest member capacity (0.48 lb for the 12 lb triangles). A residual reading above it, from a bad tare or drift, keeps it broken. Tare, switch on zero tracking, or set `behavior().quietForce` explicitly. |
| A weight is still hanging on it | Take it off; healing waits for "hands off". |
| `healDelayMs` set very long | Lower it. |

## Too many creaks, or too few

Creaks start when the busiest intact member is above 30 % of its capacity, and come faster when the load changes ([BEHAVIOUR.md](BEHAVIOUR.md#creaking)).

| Fix | How |
|---|---|
| Fewer, more, none | `sculpture.sound().config().creakDensity`: 0 = none, 128 = default, 255 = very talkative. There is no console command for it. |
| The sketch's value is ignored | It is part of the stored record: `settings.load()` replaces a value set before it. Set it after `load()`, then `save` once. |
| DFPlayer creaks sparse | The DFPlayer plays one file at a time: creaks are skipped while anything else plays and are at least `creakGapMs` (1100 ms) apart. |
| No creaks at light loads | Expected below 30 % utilization. |

## DFPlayer silent

The DFPlayer driver follows the module's published frame format and is covered by unit tests, but has not yet been run against a physical module. Check these first, then report what you find.

| Cause | Fix |
|---|---|
| The buzzer is selected | PrattBridge uses the DFPlayer only with `USE_DFPLAYER` set to 1. |
| Wiring | Board TX, through a 1 kOhm resistor, to the module's RX. In PrattBridge the port is `DFPLAYER_PORT`, `Serial1` by default. The driver never listens to the module, so its TX can stay unconnected. |
| Port speed | `DFPLAYER_PORT.begin(9600)` before `audio.begin(...)`, as in PrattBridge. |
| Card layout | FAT32; the files in a folder `/mp3` at the root of the card, named `0001.mp3` to `0011.mp3` ([SOUND.md](SOUND.md#putting-it-on-a-dfplayer)). The track number is the `SoundId`. |
| Expecting sound at once | `begin(volume, nowMs)` sends nothing for 1.5 s while the module indexes the card, then one command every 60 ms (the module drops commands that arrive closer together): select the SD card, set the volume, then play. The queue holds four commands; when it is full the oldest is dropped. |
| Volume | `begin(volume, ...)` and `setVolume()`, 0 to 30. PrattBridge uses 24. |
| Sound switched off | `sound on`, then `save`; the flag is part of the stored record. |
| A sound is skipped | One file at a time: a sound with lower priority than the one playing is dropped (alarm, then collapse, then snap and buckle, then boot, heal, fault and tare, then touch and warning, then creaks). |

## The console does not answer

| Cause | Fix |
|---|---|
| Wrong baud rate | 115200 in every example that opens the serial port (`Serial.begin(115200)`). |
| No console in this build | Minimal and SimulatedDemo have none. ClassicTriangle and TwoCellTriangle build it only where `ITRUSS_BOARD_BIG` is 1, so not on Uno, Nano or Leonardo; set `USE_CONSOLE` to 1 at the top of the sketch if the flash allows (it needs about 9 KB). |
| Line ending set to "No line ending" | A command runs when a carriage return or a line feed arrives. Use Newline, Carriage return or Both NL & CR. |
| The line is too long | The console keeps the first 39 characters of a line and drops the rest; what is left is run as the command. |
| A typo | `unknown command - type 'help'`. Commands are case-insensitive; backspace works. |
| The banner never appeared | On boards with native USB (Leonardo, ESP32-S3, ...) only SelfTest and Calibration wait for the serial monitor. Type `help`. |
| The screen is flooded | `stream 0` stops the telemetry, `watch off` the live readings. |
| A sketch of your own | `console.update(now)` has to be called on every pass of `loop()`, and `console.begin()` once in `setup()`. |

## Settings not kept after power-off

What is stored: each cell's scale and zero, palette, brightness, LED current budget, the snap, sound, flow and attract switches, and the creak density ([CALIBRATION.md](CALIBRATION.md#where-calibration-is-stored)). Member capacities are not.

| Cause | Fix |
|---|---|
| Not saved | `save` on the console. A button palette change in ClassicTriangle is not saved by itself. Legacy2021Hardware saves after its long-press calibration. |
| The sketch does not load settings | Minimal, TwoCellTriangle and SimulatedDemo never call `settings.load()`. TwoCellTriangle's console answers `save` with `no settings store on this board`. Put the values into the sketch. |
| Board without EEPROM | SAMD (Zero, MKR, Nano 33 IoT) and mbed boards (Nano 33 BLE, the Arduino-mbed Pico core) have `ITRUSS_HAS_EEPROM` 0. There `save` still replies `saved`, but nothing is kept, and `load` replies `nothing valid stored`. Put the values into the sketch. |
| Saved for a different number of cells | A record is only accepted by a sketch with the same number of cells. Set `kCells` in the Calibration sketch to match. `load` replies `nothing valid stored`. |
| Damaged record | A CRC or version mismatch makes `load()` ignore the record; the sketch's own values apply. Save again. |
| The zero is not what was saved | Every example except Calibration tares at power-up, which replaces the stored zero. Only the scale carries over, by design. |
| The sketch's own values win | The sketch sets something after `settings.load()`, which then overrides the stored value. |
| ESP32, ESP8266, RP2040 | The EEPROM is emulated in flash: `storage.begin()` must run in `setup()` before `load()` or `save()`. The examples do this. |
| Something else uses the EEPROM | `Settings settings(storage, baseAddress)` moves the record; it needs `Settings::size(cells)` bytes (38 for three cells). |

## Flicker

| Symptom | Cause | Fix |
|---|---|---|
| The whole LCD flickers | Something clears or rewrites it. `StatusDisplay` never clears the screen; it rewrites only characters that changed, at most every 200 ms. | Remove `lcd.clear()` and other prints to the LCD from the sketch. |
| The last digit on the LCD keeps changing | Noise in the force | `statusDisplay.setRefreshMs(500)`, or more smoothing: `cells.setSmoothingAll(alpha)` with a smaller alpha (default 0.5), or `behavior().smoothingMs` (default 70). |
| The two LCD rows switch members | The two busiest members are re-picked once a second | Expected when two members carry similar loads. |
| Plain LEDs shimmer (Legacy2021Hardware) | Pins without hardware PWM (30-38 on the Mega) are dimmed in software by `leds.service()` | Call `leds.service()` on every pass of `loop()`, keep `loop()` free of delays, or move the LEDs to PWM pins. Software dimming is smooth at medium and high brightness and shimmers at very low brightness. |
