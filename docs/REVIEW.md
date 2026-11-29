# Review of the 2020 and 2021 code

What the repository contained before version 3, what was wrong with it, and what was done about each point. The original sketches are kept unmodified in [`extras/legacy`](../extras/legacy) so that every finding below can be checked against the source.

This is written to be useful rather than polite. The 2020 and 2021 builds were student capstone prototypes and did their job: they proved that load cells in a truss can drive lights. The list is long because the bar here is "runs unattended in a public space", which is a different bar.

## Summary

| Area | State before | State now |
|---|---|---|
| Does the light follow the force? | Only above about 15 lb, and then only on/off (see F1, F2) | Continuous, on any pin or LED type |
| Members that can be shown | One per load cell; cells 2 and 3 drove cell 1's LEDs (F3) | Any number: a structural solver infers uninstrumented members |
| Responsiveness | 0.5 to 1 update per second (F5) | 50 frames per second; nothing ever waits |
| A sensor is unplugged | The sketch hangs for good (F4) | That sensor is flagged; the rest keeps running where the model allows |
| Calibration | One factor shared by all cells, lost at power-off (F7) | Per cell, stored with a checksum |
| Boards | Mega only in practice (F12) | AVR, SAMD, Renesas, ESP32, RP2040 and others through one board profile |
| Tests | None | 127 host test cases, AVR-versus-desktop parity check, CI |
| Licence | Claimed MIT, no licence file (F14) | `LICENSE` present |

## Findings

Severity: **A** = the feature does not work as described; **B** = works, but fails in normal use; **C** = maintainability or accuracy.

### F1. LED brightness is computed with integer `map()` (A)

`processLoadCell()` in the 2021 sketch (and `processForceReadings()` in 2020) does

```cpp
ledBrightness = constrain(map(abs(currentForce), 0, abs(MIN_LB), MAP_LOW, 255), 0, 255);
```

Arduino's `map()` takes `long` arguments, so the force is truncated to whole pounds before it is scaled. With the 2021 range of 30 lb, any force below 1 lb gives a brightness of exactly 0. The calibration weight of that build is 0.2969 lb.

*Now:* forces stay in floating point until the last step; brightness is `|force| / capacity` through a gamma curve, with a configurable minimum glow so a light touch is visible ([BEHAVIOUR.md](BEHAVIOUR.md)).

### F2. `analogWrite()` on pins without PWM (A)

2021 drives LEDs on pins 30 to 38 of a Mega; 2020 drives the tension LED on pin 7 of an Uno. None of those pins has PWM. On such a pin `analogWrite()` degrades to `digitalWrite()`: off below 128, fully on from 128.

Combined with F1, the 2021 LEDs stay dark until the force passes about 15 lb and then jump to full brightness. In 2020 `MAP_LOW` is 150, so the tension LED is simply on or off. "LED brightness proportional to force magnitude", as the old README has it, did not happen in the 2021 build at all, nor on the tension LED of the 2020 build.

*Now:* addressable strips need no PWM pin at all, and the plain-LED driver (`DiscreteLeds`) does its own dithering in software, so any digital pin can dim.

### F3. Every load cell drives the same two LEDs (A)

`config.h` defines nine LED pins (`RED_LED`, `RED_LED_2`, `RED_LED_3`, and so on), but `processLoadCell()` writes to `RED_LED` and `GREEN_LED` whichever cell it was called for. Cell 2 overwrites what cell 1 just displayed a few hundred milliseconds earlier. Only the first three LED pins are ever set to `OUTPUT`.

*Now:* every member owns a segment of the strip (or its own pair of LEDs), mapped explicitly with `mapMember()` or automatically with `mapEvenly()`.

### F4. A missing sensor hangs the sketch (B)

The bundled HX711 driver waits for data with `while (!is_ready());` and no timeout. A broken wire, an unpowered amplifier or a cell that is simply not fitted (the third cell is commented out for this reason) stops `setup()` or `loop()` for good, with no message.

The read loop also shifts the 24 bits out with interrupts enabled. If an interrupt stretches a clock pulse past 60 µs the HX711 goes into power-down and that sample is garbage.

*Now:* `Hx711Bank` never waits. It polls the data lines, clocks all chips of a bank together inside a short critical section, and reports chips that stop answering. `LoadCell` classifies faults (missing, stuck at the rail, frozen) and the structure degrades in steps: a redundant sensor is dropped silently, a necessary one puts the sculpture into a visible fault state instead of showing wrong forces ([TROUBLESHOOTING.md](TROUBLESHOOTING.md)).

### F5. The loop is blocked most of the time (B)

Per pass, the 2021 loop reads each cell twice with a blocking read (about 100 ms each at the HX711's default 10 samples per second) and calls `delay(500)` inside `updateLCD()` for each cell. `PASSIVE_DELAY_TIME` is 0, so the "only now and then" test around that delay is always true. Two cells cost about 1.4 s per pass. The 2020 loop adds an unconditional `delay(1000)` and takes about 2.2 s.

A sculpture that answers a push one or two seconds later does not feel connected to the push.

*Now:* no call in the library blocks. Everything takes the current time as an argument and returns; the sensor bank, the light engine (50 frames per second), the sound sequencer, the LCD and the console interleave in one `update()`.

### F6. Two samples, two answers (C)

The value printed or shown on the LCD is a different reading from the one that set the LEDs, because each function calls `get_units()` again. On a noisy cell near a threshold the LCD can say "NO LOAD" while the LED says tension.

*Now:* one filtered value per sensor per cycle feeds everything.

### F7. Calibration (B)

- `currentScale` is a single global. Calibrating cell 2 replaces the factor just computed for cell 1, and all cells then use the last one.
- The expected reading is `KNOWN_WEIGHT / CONFIG_FACTOR`, which assumes every cell sits in a member carrying the same share of the weight. That holds for the two inclined members of a symmetric triangle. It is wrong for the bottom member (which carries half of that) and for any other geometry. The comment table in `config.h` (1.73, 1.41, 2.00) lists one number per triangle; in a 30-60-90 triangle the three members need 2.00, 1.15 and 2.31.
- Calibration is skipped when the reading is within 0.05 of zero, which is also what an uncalibrated or disconnected cell reads.
- The result is not stored: every power cycle goes back to `DEFAULT_SCALE`.
- The button is read without `pinMode()`, without debounce and without edge detection: a floating pin calibrates at random, a held button calibrates on every pass.
- The result message ("Calibration completed", 21 characters) is printed to a 16-column LCD at wherever the cursor happened to be.

*Now:* each cell has its own scale and zero, set from the console or a button (debounced, long-press), stored in EEPROM with a CRC and a version, and ignored cleanly when the record does not match. In model mode the expected force in each member for a known weight comes from the solver, for any geometry. See [CALIBRATION.md](CALIBRATION.md).

### F8. 2020 calibration constants are placeholders (B)

The 2020 sketch tares with a scale of 2280 and then runs with -7050. Both match the example values that ship with the HX711 library and with a widely copied breakout tutorial; neither is a measurement of this cell, so the "lbs" it prints are not pounds. The comments on `MIN_LB` and `MAX_LB` also contradict the code about which sign is tension.

*Now:* one sign convention everywhere (tension positive), stated in the API and enforced by tests.

### F9. LCD handling (C)

Each reading is printed, held for 500 ms and then both rows are blanked, so the display flickers and each value is visible half the time. The row is chosen by comparing a `String` with `"CELL1"`; a third cell would overwrite row 1. The splash text "Interactive Truss" is 17 characters wide.

*Now:* `StatusDisplay` keeps a shadow copy and rewrites only the characters that changed, at a limited rate. It shows the two busiest members, or the state (collapse, fault, re-welding).

### F10. `String` objects in the hot path (C)

Cell names travel by value as `String` through every call of the main loop. On an AVR that is heap allocation several times per pass; long-running sketches written this way are a classic source of fragmentation crashes.

*Now:* no heap anywhere in the library. Text lives in flash.

### F11. No model of the structure (design)

Each displayed member needs its own load cell and amplifier. A sculpture with twenty members would need twenty cells cut into its members.

*Now:* this is the main new idea. The truss is described once (joints, members, supports, load points), and a direct-stiffness solver works out every member force from a few cells. See [THEORY.md](THEORY.md).

### F12. Portability (B)

The README lists "Uno, Nano, Mega, or similar", but the 2021 pin map uses pins 30 to 38 and 52, which only a Mega has. The HX711 copy uses AVR-era timing assumptions.

*Now:* board differences live in one header ([`BoardProfile.h`](../src/itruss/boards/BoardProfile.h)); the core does not include `Arduino.h` at all. See [BOARDS.md](BOARDS.md) for what has and has not been verified.

### F13. Repository hygiene (C)

- Folder names with spaces (`2020 Code/`) break command-line tools and the Arduino library layout.
- The vendored driver is named `HX771` (the chip is the HX711). The README's file listing calls the same file `HX711.h` in one line and `HX771.cpp` in the next.
- The same third-party library is copied twice, in two slightly different versions.
- No `.gitattributes`, no formatting configuration, no build or CI of any kind.

### F14. Documentation (C)

- The README and file headers say "MIT License, see the LICENSE file". There was no licence file, which legally means "all rights reserved".
- "Enhanced error handling and validation" (2021 feature list): there is none; see F4.
- The 2021 hardware list says six LEDs; the configuration defines nine; the code drives two.
- Troubleshooting consists of "check connections".
- No wiring diagram, no calibration procedure with numbers, no description of the truss the code was written for.

*Now:* see the [documentation index](README.md). One decision is left to the owners: the new `LICENSE` names the three authors credited in the old README as copyright holders. Please confirm or correct that list.

## What was kept

- The colour language of the 2021 build (red = tension, green = compression) is still available as the `Classic` palette. The default is now red and blue, because red against green is the pair that most colour-blind visitors cannot tell apart.
- The 2021 pin map is supported as it was built: [`examples/Legacy2021Hardware`](../examples/Legacy2021Hardware) runs the new firmware on the old wiring.
- Pounds as the display unit.
- The measured scale factors (27470 and about 19470 counts per pound) are quoted in [CALIBRATION.md](CALIBRATION.md) as starting values.

## What this review could not cover

The physical sculpture was not available. Nothing here is a statement about the load cells, the wiring or the frame, and version 3 itself has not yet run on that hardware. [BRINGUP.md](BRINGUP.md) is the procedure for the first power-up.
