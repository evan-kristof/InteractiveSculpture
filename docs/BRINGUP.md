# First power-up

A checklist for bringing up a new build, one subsystem at a time. Each step proves one thing before the next step depends on it, so when something does not work you know where to look.

Version 3 of the firmware has not yet been run on a physical sculpture: no real load cells, LED strip, DFPlayer or LCD have been connected to it. What is verified is the logic (162 host test cases, built with GCC and with Clang, the library with `-Werror`, the GCC build run under AddressSanitizer and UBSan), the AVR builds for Uno, Nano, Mega and Leonardo, the same test program on a simulated ATmega2560 with output matching the desktop build, the Timer 1 buzzer on a simulated Uno and Mega and `millis()` on a simulated Mega, and the whole chain running as WebAssembly in the [simulator](SIMULATOR.md). Boards other than these four AVR boards exist only as CI builds that had not run at the time of writing: treat them as "should build" ([BOARDS.md](BOARDS.md#what-has-and-has-not-been-verified)). This procedure is how to find out what the real hardware does. Please report the result with the [hardware report](../.github/ISSUE_TEMPLATE/hardware_report.md) template, good or bad.

## Before you start

You need the Arduino IDE (or `arduino-cli`) with this library and Adafruit NeoPixel installed (every example except Calibration and Legacy2021Hardware includes `<Adafruit_NeoPixel.h>`; Legacy2021Hardware needs `LiquidCrystal` instead), and a serial monitor set to **115200 baud**.

The examples take their pins from [`BoardProfile.h`](../src/itruss/boards/BoardProfile.h). The defaults for the common boards:

| Board | LED data | Buzzer | Button | HX711 SCK (shared) | HX711 DOUT, cells 1-6 |
|---|---|---|---|---|---|
| Uno, Nano, Leonardo, Uno R4, Nano Every, SAMD | 6 | 9 | 7 | 2 | 3, 4, 5, A0, A1, A2 |
| Mega 2560 | 6 | 11 | 7 | 22 | 23, 24, 25, 26, 27, 28 |
| ESP32 | 13 | 25 | 27 | 18 | 19, 23, 32, 33, 26, 14 |
| RP2040 | 16 | 17 | 18 | 2 | 6, 7, 8, 9, 10, 11 |

Other boards (among them the ESP32-C3, with five data pins, and the ESP8266, with three), and the 3.3 V versus 5 V notes, are in [BOARDS.md](BOARDS.md) and [WIRING.md](WIRING.md#33-v-boards). The wiring itself is in [WIRING.md](WIRING.md). The button goes from its pin to GND; the internal pull-up is used.

> [!WARNING]
> Power the LED strip from a 5 V supply sized for it, not from the board's 5 V pin for more than a handful of LEDs. Every sketch sets a current budget (`LightConfig::maxMilliamps`), but that budget is an estimate made by the firmware, not a fuse. Step 6 checks it against a meter.

## Step 1: SelfTest

Proves: the board runs, the LEDs light in the right colours, the buzzer sounds, the button is read.

**Connect** the LED strip, the buzzer and the button. Load cells are not needed yet.

**Upload** [`examples/SelfTest`](../examples/SelfTest/SelfTest.ino). Set `kPixels` to the number of LEDs on your strip (36 by default) and `kCells` to the number of HX711s you will have (3 by default). `kCells` can be at most the number of data pins the board profile has: six on most boards, five on an ESP32-C3, three on an ESP8266. More stops the build with `This board's profile has fewer load-cell data pins than the sketch needs: define ITRUSS_PIN_HX_DATA with your own pins, or use fewer cells`.

**You should see**, on the serial monitor:

```text
Interactive Truss self-test - board profile: AVR
pixels on 6, buzzer on 9, button on 7, HX711 clock on 2
```

(`Mega 2560`, `ESP32`, `RP2040` ... on other boards, with their pins: on a Mega, `pixels on 6, buzzer on 11, button on 7, HX711 clock on 22`.) Then the four tests, repeating forever:

1. `[1/4] LEDs` - the whole strip red, then green, then blue, 0.7 s each and dim (40 of 255); then a single white dot runs from the first LED to the last, 25 ms per LED. The line `36 LEDs driven. Colours in the wrong order? Change NEO_GRB in the sketch.` follows.
2. `[2/4] Sound` - ten sounds, each announced by name: `boot` (four rising notes), `touch` (a short chirp), `creak (a single tick)`, `warning` (two alternating tones), `snap (tension)` (a high falling sweep, then a second one), `buckle (compression)` (a lower sweep and a low thud), `collapse` (a run of falling sweeps), `heal` (six rising notes), `fault` (three low buzzes), `tare` (two short rising beeps). On an Uno, Nano, Leonardo or Micro with the buzzer on pin 9, and on a Mega with it on pin 11, Timer 1 makes the tones in hardware; on other pins and boards `tone()` does ([WIRING.md](WIRING.md#buzzer)).
3. `[3/4] Load cells` - with no cells connected, one line per cell: `cell 1: NO DATA - check power, the DOUT wire and the shared SCK wire`. That is correct for now.
4. `[4/4] Button: press it now (5 s)` - a press and release prints `short press`; holding it for 1.2 s prints `long press`. No press prints `no press seen`.

Then `--- done, starting over ---`.

**If not:**

| Symptom | Check |
|---|---|
| nothing on the serial monitor | baud rate 115200; the right port. Boards with native USB (Leonardo, ESP32-S3, ...) wait up to 3 s for the monitor; open it and press reset. |
| first line shows unexpected pins | the board selected in the IDE; a `#define ITRUSS_PIN_...` override |
| no LED lights | data wire on the pin printed after `pixels on`; the strip's input end; LED supply on; ground shared between supply and board ([WIRING.md](WIRING.md)) |
| red shows as green, or green as red | the strip's colour order: change `NEO_GRB` (for example to `NEO_RGB`) in this sketch and in the sketch you will run later |
| only part of the strip lights | `kPixels` too small, or a broken joint in the strip after the last lit LED |
| LEDs flicker or the board resets during the colours | supply or wiring too weak even at this low brightness; fix before step 2 |
| no sound | buzzer on the pin printed after `buzzer on`: a piezo directly, a speaker only through a transistor. A sketch that also uses the Servo library (on an Uno, Nano or Leonardo; on a Mega from its 13th servo), or `analogWrite()` on pin 10 (Uno, Nano, Leonardo) or 12 (Mega), clashes with the Timer 1 tone; see [Troubleshooting](TROUBLESHOOTING.md#buzzer-silent-or-servo-and-pwm-misbehaving). |
| `no press seen` while pressing | button wired to GND and to the pin printed after `button on` |

## Step 2: SimulatedDemo

Proves: every effect works on your LEDs and buzzer, at full brightness, with no sensors involved.

**Connect** the same LEDs and buzzer.

**Upload** [`examples/SimulatedDemo`](../examples/SimulatedDemo/SimulatedDemo.ino). Set `kLedBudgetMilliamps` (800) to what your LED supply can deliver. The sketch chooses its truss by board:

| Board | Truss | LEDs |
|---|---|---|
| Uno, Nano, Leonardo (`ITRUSS_BOARD_BIG` 0) | three members in direct mode, as ClassicTriangle | 36: 12 per member |
| everything else | 23-member cross-braced Pratt bridge | 184: 8 per member (fewer LEDs show fewer members) |

**You should see and hear:**

1. **Boot sweep**, 1.2 s: a red wipe runs along the whole strip and holds, then green, then blue (280 ms each), then the strip goes white and fades out (360 ms). At the same time the boot chime (four rising notes). Every LED should show all three colours; one that does not has a bad channel or the wrong colour order.
2. **The demo script**, repeating. About every 6 seconds a load ramps up (2.6 s), holds (1.4 s), releases (1.3 s) and pauses (0.9 s). The steps go to 55, 82, 68, 96, 74 and 135 % of the load at which the first member reaches its limit.
   - On the triangle each step loads one member, with a quarter of the opposite force in the other two, and alternates between pulling and pushing: tension red to orange, compression blue to cyan in the default palette.
   - Above 30 % of a member's capacity the buzzer starts to tick (creaks).
   - At 82 %, 96 % and 74 % the loaded member pulses slowly (warning, from 70 %) with the warning sound; at 96 % it turns near-white, and a few of its LEDs light up a little brighter now and then (critical, from 90 %; a member with fewer than eight LEDs gets none).
   - The sixth step goes past the limit: the member snaps (a white flash, the light recoils from the break and leaves embers). On the triangle that step is a push, so it buckles, with the buckle sound, and one snap is a collapse: two white flashes over red, then a steady red glow that goes dark member by member, spreading out from the failure, and the collapse sound.
   - After the load is gone, 2.5 s of quiet (and at least 2.5 s of wreckage), then the heal: a bright seam runs along the broken members (after a collapse, every member) for 1.5 s with a rising run of notes.
   - On the bridge the load points take turns. When a member snaps the load visibly moves to its neighbours; the cross-braced centre panels can lose a diagonal without collapsing.

**If not:**

| Symptom | Check |
|---|---|
| everything dimmer than in step 1, especially in white effects | the current budget at work: `kLedBudgetMilliamps` scales whole frames down to fit. See [Troubleshooting](TROUBLESHOOTING.md#leds-dim-or-dimming-on-bright-effects). |
| the board resets on the white boot fade or on a collapse | supply or wiring cannot deliver the current; lower `kLedBudgetMilliamps` or fix the supply |
| colours right in the boot sweep but wrong in the demo | that is the palette, not the wiring ([Troubleshooting](TROUBLESHOOTING.md#wrong-colours)) |
| no creaks, but the other sounds work | expected below 30 % utilization; at higher loads see `SoundConfig::creakDensity` |

## Step 3: one load cell on the bench

Proves: one HX711 and one cell deliver clean data, can be zeroed and calibrated, and a lost cell is detected.

**Connect** one HX711 with its load cell: SCK to the shared clock pin, DOUT to the first data pin (Uno: D2 and D3), power and ground. Keep the cell on the bench, where you can load it with a known weight.

**Upload SelfTest** with `kCells = 1`. Leave the cell alone during `[3/4]`.

**You should see** a line like

```text
      cell 1: 10 samples/s, average 51234, noise 180 counts
```

(numbers will differ). The sketch's own guideline: `Expect 10 (or 80) samples/s and a few hundred counts of noise at most.` The average is the cell's raw offset; any value is fine as long as it is not at the end of the range. Press on the cell during the next round: the average moves.

| SelfTest says | Meaning |
|---|---|
| `NO DATA - check power, the DOUT wire and the shared SCK wire` | the HX711 never signalled "data ready": no power, DOUT on the wrong pin, or SCK not connected. The data pin has a pull-up, so an unplugged DOUT reads as "never ready". |
| `<- railed: load cell wires open or swapped` | readings at the end of the ADC range: the bridge is open, shorted or wired wrongly |
| `<- frozen: the amplifier answers but sees no bridge` | the same value every time |

**Then upload** [`examples/Calibration`](../examples/Calibration/Calibration.ino) with `kCells = 1` and follow [CALIBRATION.md](CALIBRATION.md#step-by-step-with-the-calibration-sketch): `tare`, a known weight, `cal 1 <weight>`. Check:

- With the weight off, the live reading returns to about `+0.000`; with it on, it reads the weight. Repeat a few times and note how closely the readings agree; put the spread in your report.
- Pulling on the cell reads positive, pushing negative (once calibrated with the right sign).
- **Unplug DOUT.** Once the cell has delivered nothing for 0.6 s it is marked missing, and the next live reading (they come every 0.4 s) shows `1:FAULT`, and `status` ends the cell's line with `FAULT 1` (missing). Plug it back in: once the amplifier has delivered three conversions in a row, the readings return by themselves. A `tare` typed while it is unplugged is not kept for later: the cell comes back with the zero it had.

You do not need to `save` here; the record for one cell would not be loaded by a three-cell sketch anyway (`load` answers `nothing valid stored`). `wipe` removes it if you did, and the next `save` with more cells replaces it.

## Step 4: all load cells

Proves: every cell works alongside the others on the shared clock, and each one is calibrated with the right sign.

**Connect** all HX711s: every SCK to the shared clock pin, DOUT to the data pins in order (cell 1 to the first). The default pins allow six cells (five on an ESP32-C3, three on an ESP8266). Mount the cells in the sculpture.

**Upload SelfTest** with `kCells` set to your number of cells. Every cell should report the same sample rate; the driver reads amplifiers on one clock together.

**Calibrate** with the Calibration sketch (`kCells` set to match) on the assembled sculpture, using the influence of each member as described in [Which force to type](CALIBRATION.md#which-force-to-type). Then `save`: it writes the record, commits it and reads it back, and answers `saved` only if the memory took it and it reads back intact. It stores the calibration and nothing else, so it leaves alone the palette, LED budget and switches that the sculpture's own sketch keeps in the same record. Note the scales that `status` prints: the record is kept in one copy only ([CALIBRATION.md](CALIBRATION.md#a-single-copy)).

Check, with `watch` on:

- Hands off: every cell close to zero.
- Press each member in turn by hand, and pull it: compression negative, tension positive, on the cell in that member. A sign the wrong way round means that cell was calibrated with the wrong sign; redo its `cal`.
- Unplug one cell's DOUT: that cell shows `FAULT`, the others carry on at full rate (the driver stops waiting for an amplifier that is more than 250 ms late, and reports it missing after 600 ms). Plug it back.

The 2021 wiring (Legacy2021Hardware: one clock pin per amplifier) does not fit the Calibration sketch, which assumes a shared clock. SelfTest does not fit that build either: it drives an addressable strip and expects the shared-clock pins of the board profile, while the 2021 build has plain LEDs on pins 30-38 and its buzzer on pin 46. Go to step 5 and calibrate with the sketch's own console.

## Step 5: the real sketch

Proves: the whole sculpture works: sensors, structure, lights and sound together.

| Sketch | Cells | Mode | Console | Stored settings | Board |
|---|---|---|---|---|---|
| [Minimal](../examples/Minimal/Minimal.ino) | 3, one per member | direct | no | no | any |
| [ClassicTriangle](../examples/ClassicTriangle/ClassicTriangle.ino) | 3, one per member | direct | not on Uno, Nano, Leonardo, Micro | yes, except on Leonardo and Micro | any |
| [TwoCellTriangle](../examples/TwoCellTriangle/TwoCellTriangle.ino) | 2, in the rafters | model | not on Uno | with the console | Uno or bigger; not Nano, Leonardo, Micro (does not fit) |
| [PrattBridge](../examples/PrattBridge/PrattBridge.ino) | 5, at the hangers | model, 23 members | yes | yes | not Uno, Nano, Leonardo, Micro; not ESP8266 (three data pins) |
| [Legacy2021Hardware](../examples/Legacy2021Hardware/Legacy2021Hardware.ino) | 3, one per member, separate clocks | model | yes | yes | Mega 2560 only |

Start with Minimal or ClassicTriangle if the sculpture allows it: direct mode has the fewest moving parts.

**You should see and hear**, at power-up:

1. The boot sweep and the boot chime, as in step 2.
2. A second or so after power-up, a short green flash over the whole strip and the two-beep tare sound: the power-up tare has finished. Keep hands off until then. A cell that is not answering at power-up is waited for until it is reported missing, 0.6 s on; it gets its first tare when it comes back, so keep hands off then too.
3. On sketches with a console, the banner:

   ```text
   Interactive Truss 3.0.0 | members 3 sensors 3 | ok
   type 'help'
   ```

   The last word must be `ok`. Anything else is the reason `begin()` failed ([Troubleshooting](TROUBLESHOOTING.md#begin-returns-an-error)). TwoCellTriangle reports `sensors 2`, PrattBridge `members 23 sensors 5`.
4. At rest a faint glow, and a slow wave of light drifting along the sculpture (Legacy2021Hardware turns the wave and the resting glow off: its plain LEDs stay dark until loaded).

Then load it:

- **Touch it**: a short chirp, and the loaded members take their colour: red to white-hot for tension, blue to ice-white for compression in the default palette (Legacy2021Hardware: red and green, as in 2021).
- **Push harder**: brighter, hotter colours; bands of light running outwards on members in tension and inwards on members in compression; creaks.
- **Near the limit** (the examples use 20 lb in tension and 12 lb in compression for the triangles): a slow pulse, then near-white with a few LEDs glinting. More than 150 ms over the limit: snap. On the triangle, a collapse.
- **Let go**: 2.5 s later the heal.

With the console, `status` shows the state and the force in every member; compare it with what you expect from your push.

**Now unplug one cell's DOUT** and watch what the firmware does with it:

| Sketch | Expected |
|---|---|
| Minimal, ClassicTriangle | that member blinks amber twice every 2 s, the fault sound plays (three low buzzes); the other members keep working |
| TwoCellTriangle, PrattBridge | every member blinks amber: with as many cells as load points there is none to spare, and the structure enters its fault state rather than show wrong forces |
| Legacy2021Hardware | the LCD shows `SENSOR FAULT` / `check wiring` when the remaining cells cannot determine the loads; otherwise it carries on and only the fault sound tells you (see the note below) |

Plug it back: the fault clears by itself. A structure that was in its fault state goes back to rest, or, if members had snapped, to showing them (collapsed if what is left cannot stand); it then heals as usual once nobody is pushing.

> [!NOTE]
> Legacy2021Hardware has three cells for two load points, so it can lose one, but not just any one. In this triangle the tie and the right rafter meet at the roller support, and the balance of that joint makes the tie force exactly -0.5 times the right rafter force whatever the load. Those two cells therefore carry the same information: losing cell 1 or cell 2 leaves enough to carry on, losing cell 3 (left rafter) should leave the loads undetermined and put the sculpture into its fault state. The host tests check part of this on the same triangle: without cell 1 the loads still come out right, and without a second cell the structure goes into its fault state. Check the rest when you test it, and report what you see.

**Sketch-specific checks:**

- **ClassicTriangle**: short press tares (green flash, tare beep), long press steps to the next palette.
- **TwoCellTriangle**: the tie has no cell and still lights, in tension when the apex is pushed down. Short press tares.
- **PrattBridge**: short press tares, long press heals at once. `demo on` runs the scripted loads instead of the sensors; overloading a real cell still raises the red and white alarm while the demo plays. With a DFPlayer (`USE_DFPLAYER` set to 1 at the top of the sketch, module RX through 1 kOhm to the TX of `DFPLAYER_PORT`, `Serial1` by default, card prepared as in [SOUND.md](SOUND.md#putting-it-on-a-dfplayer)), the first sample plays about 1.6 s after power-up: the driver waits 1.5 s for the module to read the card, then sends one command every 60 ms. On the ESP32 family the TX pin is `ITRUSS_PIN_DF_TX` (4 on an ESP32, 13 on an ESP32-S3, 2 on an ESP32-C3). The DFPlayer driver has never run against a physical module; this is its first test.
- **Legacy2021Hardware**: the LCD shows `Truss sculpture` / `push or pull me!` at rest and the two busiest members under load (`M02 C  5.5lb 46%`: member 2, compression, 5.5 lb, 46 % of its capacity). Short press tares. Long press calibrates against `kKnownWeight` on the apex and stores the result if every cell saw the weight: the LEDs flash green when it is stored, red when it is not, and the serial port names each cell that was not calibrated (`cell 3 not calibrated: hang the known weight from the apex first`). The LEDs on pins 30-38 have no hardware PWM and are dimmed in software; at very low brightness they can shimmer.

## Step 6: power budget

Proves: the LED current stays within what the supply can deliver, with the effects that light the most.

**Connect** a multimeter (or a supply with a current display) in the LED supply line.

The firmware estimates the current of every frame from the pixel values (`milliampsPerChannel`, 20 mA per colour channel at full duty for WS2812B, plus 1 mA per LED), and scales the whole frame down when the estimate is above `maxMilliamps`. 0 means no limit. The examples set:

| Sketch | `maxMilliamps` |
|---|---|
| Minimal, ClassicTriangle, TwoCellTriangle | 1500 |
| SimulatedDemo | 800 (`kLedBudgetMilliamps`) |
| PrattBridge | 6000 (`kLedBudgetMilliamps`) |

A stored record replaces it if a sketch with lights has saved one: every `save` there stores the budget in force at the time. A `save` in the Calibration sketch changes only the calibration in the record and never touches the budget ([What loading replaces](CALIBRATION.md#what-loading-replaces)). Check the value with `power` on the console.

Trigger the bright effects and read the meter:

- the white fade at the end of the boot sweep (power-cycle the board);
- a collapse: `break 1` on the console of a triangle sketch snaps member 1 and flashes the other members white twice over red; they then glow red until the darkness spreading out from the failure reaches them; SimulatedDemo collapses once per pass of its six-step script;
- a fully loaded sculpture.

The console's `status` prints the estimate for the last frame (`leds 1500mA`). When the limiter is working it shows exactly the budget.

The flashes are short (the two white flashes of a collapse come within its first 320 ms), so a slow meter may show less than the peak; a board that resets, or white turning yellow or orange towards the far end of the strip, is the more reliable sign of a supply at its limit. If the meter reads more than the estimate, lower the budget with `power <mA>` (and `save`), or raise `sculpture.lights().config().milliampsPerChannel` in the sketch.

## Step 7: soak run

Proves: the sculpture runs unattended without resets, drift or spurious faults.

Leave the real sketch running for several hours, ideally as long as an exhibition day, in the room where it will stand.

On boards with a console, type `stream 1000` and log the serial output to a file with a terminal program that can. Each line is one JSON object: `{"t":...,"s":...,"a":...,"L":[...],"F":[...],"U":[...],"P":[...]}` with the time in ms, the state, the alarm flag, the loads, the member forces, the utilizations in percent and the member phases. The time is an unsigned count of milliseconds since power-up and wraps to 0 after 49.7 days. Events appear as their own lines, for example `{"t":5230,"e":"sensor_lost","i":1,"v":0}`; `i` counts from 0 here, so that is cell 2. Look for:

| In the log | Means |
|---|---|
| `t` jumping back to a small number | the board reset: supply, brown-out, or a crash (or 49.7 days have passed) |
| `sensor_lost`, `fault` | a cell dropped out; check its connector and cable |
| `alarm` | a cell reached 90 % of its rated capacity |
| `F` values at rest wandering away from zero | drift: zero tracking (`setZeroTrackingAll`) off or its window too small, or drift of more than four windows since the last tare, which zero tracking does not follow; or a load sitting on the sculpture |
| `snap` with nobody near it | knocks or noise above the limit; see [Troubleshooting](TROUBLESHOOTING.md#members-snap-too-easily-or-never) |

Without a console (Minimal, and ClassicTriangle or TwoCellTriangle on a small board), watch for a boot sweep that was not caused by you (a reset), amber blinks, and members that keep glowing at rest.

## Results

Copy this table into a [hardware report](../.github/ISSUE_TEMPLATE/hardware_report.md); it has the same seven steps.

| Step | Result | Notes |
|---|---|---|
| 1. SelfTest | | |
| 2. SimulatedDemo | | |
| 3. One cell with Calibration | | |
| 4. All cells | | |
| 5. The real sketch | | |
| 6. Power budget | | |
| 7. Soak | | |

Add the board, the load cells and amplifiers, the LEDs and supply, and the shape of the truss. A report of what went wrong, or what this page got wrong, is as useful as one that says everything worked.
