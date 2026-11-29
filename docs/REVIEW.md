# Review of the 2020 and 2021 code, and of version 3

What the repository contained before version 3, what was wrong with it, and what was done about each point. The original sketches are kept unmodified in [`extras/legacy`](../extras/legacy) so that every finding below can be checked against the source.

This is written to be useful rather than polite. The 2020 and 2021 builds were student capstone prototypes and did their job: they proved that load cells in a truss can drive lights. The list is long because the bar here is "runs unattended in a public space", which is a different bar.

The last part, [Review of version 3](#review-of-version-3), holds the new firmware to the same bar.

## Summary

| Area | State before | State now |
|---|---|---|
| Does the light follow the force? | Only above about 15 lb, and then only on/off (see F1, F2) | Continuous, on any pin or LED type |
| Members that can be shown | One per load cell; cells 2 and 3 drove cell 1's LEDs (F3) | Any number: a structural solver infers uninstrumented members |
| Responsiveness | 0.5 to 1 update per second (F5) | 50 frames per second; nothing waits for a sensor, and the telemetry stream never waits for the serial port |
| A sensor is unplugged | The sketch hangs for good (F4) | That sensor is flagged; the rest keeps running where the model allows |
| Calibration | One factor shared by all cells, lost at power-off (F7) | Per cell, stored with a checksum |
| Boards | Mega only in practice (F12) | AVR, SAMD, Renesas, ESP32, RP2040 and others through one board profile; only the AVR builds have been compiled so far, the others are CI jobs that have not run yet |
| Tests | None | 166 host test cases (7137 checks), and the 27 truss and solver cases again with the solver as 2 KB boards build it, all compiled with GCC and with Clang; an AVR-versus-desktop parity check and an AVR timer check in the simavr simulator; a CI workflow that has not run yet |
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

*Now:* nothing in the library calls `delay()` or waits for a sensor. Everything takes the current time as an argument and returns; the sensor bank, the light engine (50 frames per second), the sound sequencer, the LCD and the console interleave in one `update()`. The telemetry stream goes out only as fast as the serial port takes it. Replies to typed commands, and event lines, are written at once and can hold the loop while the port sends them.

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

*Now:* the default pins of every board family live in one header ([`BoardProfile.h`](../src/itruss/boards/BoardProfile.h)), and the little code that depends on a family's Arduino core (critical sections, EEPROM, timers) is in the Arduino glue under [`src/itruss/arduino`](../src/itruss/arduino); the core does not include `Arduino.h` at all. See [BOARDS.md](BOARDS.md) for what has and has not been verified.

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

## Review of version 3

### Why there was a second review

The first version of these pages was written for the first development build of version 3, and it presented that build as finished. Some of what it said had not been checked against the code as closely as the 2020 and 2021 sketches were above. The [flashing section](BEHAVIOUR.md#flashing) said that a unit test counted the flashes of every effect, so that a later change could not quietly break the limit; the test summed the whole strip only, and two effects flashed five to nine times a second on single members. The summary at the top of this page said that nothing ever waits; on the bridge, the console waited for the serial port on every telemetry line. That is why the new firmware was reviewed in turn, against the same bar. This is that review: what was wrong, how serious it was, and what was done.

### How it was done

The firmware was split into four parts: the sensor chain (load cells and HX711 amplifiers), the structure and its solver, the light and sound output, and the application layer (settings, console, board profiles and examples). Each part was read for defects. Every finding then went to a second, independent check, whose task was to refute it or to reproduce it, with a small program where one could be written. None was refuted: 30 of the 34 findings were confirmed as reported, and 4 in part.

The severities are those of the first reading: high, medium or low. Where the second check rated a finding lower, both are given. Each "what was done" below has been checked against the code as it now stands. New host tests cover the fixes to the core, the drivers, the settings and the console. The timer code in the Arduino glue is checked in the simavr simulator. The time-weighted dimming of plain LEDs, also in the glue, has been compiled (in Legacy2021Hardware, for the Mega) but no test covers it, and the code written for one board family only has not been compiled yet (see [What this review could not check](#what-this-review-could-not-check)). The [changelog](../CHANGELOG.md#fixed) also lists fixes that did not come from this review.

A later check of the documentation against the code found a case that the fix for the interrupted tare had missed: a tare asked for while a cell was out was kept, and carried out when the cell came back, possibly with somebody leaning on it. That is fixed and tested now. An earlier version of this page also listed the unchecked write to flash among what was left; that is fixed too.

| Area | Findings | High | Medium | Low | Fixed | Fixed in part, or documented |
|---|---|---|---|---|---|---|
| [Sensors](#sensors) | 6 | 0 | 3 | 3 | 6 | 0 |
| [Structure and solver](#structure-and-solver) | 8 | 2 | 4 | 2 | 8 | 0 |
| [Light and sound](#light-and-sound) | 7 | 2 | 2 | 3 | 5 | 2 |
| [Settings, console, boards and examples](#settings-console-boards-and-examples) | 13 | 1 | 6 | 6 | 9 | 4 |
| All | 34 | 5 | 15 | 14 | 28 | 6 |

### Sensors

| Finding | Severity | What was done |
|---|---|---|
| Zero tracking moved the zero by 3 % of the gap with every sample, with no limit on the total. At 80 samples a second a push that grew slowly enough stayed inside the tracking window and was swallowed; letting go then left an offset that tracking never removed. | medium; low on checking (at the default 10 samples a second only creep is that slow) | Tracking goes by the clock, with a time constant of 60 s, and never moves the zero more than four windows from where the last tare or `setCalibration()` put it. |
| An amplifier with a loose data contact held the healthy ones on the same clock to about 3 samples a second instead of 10, with gaps of up to 0.6 s. | medium | Once it has started, an amplifier more than 250 ms late loses its standing and the others carry on without it; it is waited for again only after three conversions in a row, each less than 250 ms after the one before. Before its first conversion it is waited for up to the 600 ms timeout, so that a chip still settling after power-up is not called late. A silent one is still reported as missing after 600 ms, and earns its standing back the same way. |
| A tare cut short by a fault (cell missing, railed or frozen) was finished when the cell came back, possibly hours later and under load, from old and new samples together. In the check's repro the cell then read −3.125 lb at rest. | medium | The tare is abandoned and the zero kept. A tare asked for while the cell is out is not kept for later either. Only a cell that has not been tared since power-up is tared when it turns up. |
| On the ESP32 the HX711 clock pulse was guarded by `noInterrupts()`, which did nothing before version 2 of the ESP32 core. The HX711 powers down if its clock stays high for 60 µs. | low | A FreeRTOS critical section (`portENTER_CRITICAL`). |
| With gain 64 or 32, the first conversion after start-up was still measured at the power-on setting (channel A, gain 128), and it went into the tare. | low (no example uses those gains) | The first conversions after `begin()` and `powerUp()` are thrown away: two, or five when the input is not channel A at gain 128. |
| On the ESP8266, cell 3's data line was GPIO16, which has no pull-up: an unplugged amplifier floated instead of reading "not ready". | low | The clock moved to GPIO16, where an output needs no pull-up; data is on GPIO4, 5 and 13, three cells at most. |

### Structure and solver

| Finding | Severity | What was done |
|---|---|---|
| A sensor fault during a heal left members in the Healing phase for good, where they neither warned nor snapped. After a collapse every member heals, so the whole sculpture was stuck until the sketch restarted. | high | However a heal ends, no member is left half-welded. |
| The solver called some mechanisms stable. Its pivot threshold, 1e-5 of the largest stiffness term, was below the round-off of 32-bit floats on bigger trusses, so some snaps that should have been a collapse were not: 1 of the 31 single snaps of an 8-panel Warren truss, 23 of 119 at 30 panels, 5 of 45 on a 12-panel Howe truss, 4 of 61 on an unbraced 16-panel Pratt truss. The six-panel bridge of the examples was not affected. | high; medium on checking (only trusses of eight panels or more, bigger than any example) | An exact count first, then a factorisation with diagonal pivoting and a threshold that grows with the size of the truss; on 2 KB boards a plain factorisation with a threshold of 1e-4. A test checks the verdicts against a double-precision reference ([Theory](THEORY.md#snap-redistribution-and-collapse)). |
| The hold-off after a heal was an absolute time compared as a signed difference: after 24.9 days without a heal, nothing could snap for the next 24.9 days. | medium | A flag and a duration. |
| A fault that cleared always went back to Rest. A collapsed or damaged structure then kept its broken members, and nothing healed until somebody touched it. | medium | Back to Active, Collapsed or Rest, according to what is broken. |
| `heal()` (a long press, the console) or `snapMember()` during a fault left the fault state while the sensors were still unusable: hands were ignored and no fault was shown. | medium | During a fault `heal()` mends the members without the show and the fault stays; `snapMember()` is refused. |
| While a demo or injected loads were playing, the load cells' overload alarm was not updated. | medium; low on checking (the alarm only warns) | The cells feed an alarm input of their own (`setSensorAlarm()`), whatever drives the show. |
| One NaN or infinite value from a sensor or in injected loads stayed in a member's smoothed force until the next `begin()`; that member never warned or snapped again. | low (only custom sensor code, the API or the simulator can deliver one) | Such values are ignored. |
| `Presets.h` said that the load points sit at every other bottom joint (they sit at every interior one), and a `Sculpture<>` too small for its preset was reported as having no members. | low | Comment corrected; `begin()` reports `kConfigNoMemory`. A triangle with room for only one load point is not too small: it keeps its downward load point and starts. |

### Light and sound

| Finding | Severity | What was done |
|---|---|---|
| After the collapse's two white flashes, each surviving member flickered at random, every frame, until the darkness reached it, and then gave a third white flash. The check measured five flashes a second on single members of the bridge. The flash test summed the whole strip and could not see it. | high; medium on checking (at most about 1.6 s per collapse) | A steady, slowly breathing red glow, then a 110 ms fade, and no last flash. |
| A member near its limit turned random LEDs full white, redrawn every 40 ms: six to nine flashes a second on one member, for as long as somebody leaned on it. On a single plain LED it was the whole member flashing. | high; medium on checking | Rationed glints: at most one LED in eight, lifted by a fixed amount instead of made white, each held for a third of a second; none on a member of fewer than eight LEDs. |
| The DFPlayer's queue of four commands dropped its oldest entries when it was full. A fault at power-up pushed out the "play from the card" and volume commands, and the module stayed at its own power-on volume. | medium | No queue: the set-up commands are kept apart and always go out first; after them there is one slot for the next sound. |
| On AVR boards the strip library holds interrupts off for 30 µs per LED, and the light engine writes the strip 50 times a second. With the bridge's 230 LEDs on a Mega, `millis()` lost about 29 % (708 ms counted in 1000 ms, in simavr), a `tone()` buzzer stalled on every frame, and serial input could be lost. | medium (confirmed in part) | On a Mega the lost time is added back to `millis()` (1002 ms counted in 1002 ms). On Timer 1's pin the buzzer needs no interrupt. Serial input can still be lost on any AVR with a long strip (documented). The finding also names SAMD boards. Nothing has been done for them, and nothing in the repository measures `millis()` there or on the STM32, Teensy, Renesas and megaAVR boards, on several of which the strip library also holds interrupts off. There it is untested. |
| The alarm sample was restarted every 0.7 s, so only the first 0.7 s of the 1.1 s siren was ever heard. | low | A sound that is playing is not started again. |
| The DFPlayer counted a sound's busy time from when it was asked for, not from when it was sent, so at power-up the touch chime could cut the boot chime. | low | Busy time runs from the moment the command goes out. |
| Software dimming of plain LEDs counted loop passes, not time. With a long pass now and then, a low level blinked: up to three times the requested brightness over 100 ms. | low (confirmed in part: the long-run average was right) | Dimming is weighted by time. In a simulation with 0.1 ms passes and a 4 ms pass every 20 ms, which is not one of the repository's tests, the 100 ms ripple at mid levels fell from about ±10 % to ±0.2 %. Very low levels can still shimmer when passes are long (documented). |

The flash test now measures every member as well as the whole strip; see [Flashing](BEHAVIOUR.md#flashing).

### Settings, console, boards and examples

| Finding | Severity | What was done |
|---|---|---|
| The Calibration example, which has no LEDs, saved its record with an LED current budget of 0, which means no limit, and with default palette, flags and creak density. The sculpture's own sketch loaded that record at its next start, and its LEDs then ran without the current limiter. | high | A record is made of parts and says which it holds. A sketch writes only the parts it has objects for and keeps the others as stored; `load()` applies only what was saved. |
| Console output waited for the serial port. A telemetry line of the bridge, about 300 bytes, takes 26 ms at 115200 baud, longer than the 20 ms stream period, so every line held up the sketch. | medium (confirmed in part) | The telemetry stream goes out a piece at a time, each piece only when the port's send buffer has room for it, so on a port that reports its room it never waits (one that cannot tell, such as SoftwareSerial, is written at once). Replies to typed commands and event lines are still written at once and can wait: a reply as long as `status` on the bridge holds the loop for tens of milliseconds. |
| `save` answered "saved" on boards without EEPROM, where nothing is kept, and whatever the result of the write. | medium | `save` checks the result of the write where the board reports one (`Storage::commit()`), then reads the record back, and answers `NOT saved: no working storage on this board` when nothing was kept. The ESP32, ESP8266 and RP2040 keep the bytes in RAM until the commit, so there `commit()` returns the result of `EEPROM.commit()`; on STM32 it writes the buffer to flash and reads the flash back, so that the check reads the flash and not the copy in RAM. |
| The board profile said that its defaults keep clear of the I2C pins; on the RP2040 and the ESP8266 load-cell pins were on them. | medium | The RP2040's data pins moved to GP6 to GP11. The ESP8266 has no free pins left, so GPIO4 and GPIO5 stay load-cell data pins; the profile now says so, for the ESP8266 and for the Leonardo and Micro, where the HX711 clock and first data pin are on D2 and D3. |
| `ITRUSS_DEFAULT_HX_MAX` was never checked: PrattBridge built for an ESP8266 put three load cells on one pin, and a pin list shorter than the number of cells was read past its end. | low | `ITRUSS_REQUIRE_HX_PINS` stops such a build; every example that takes its load-cell pins from the profile uses it. |
| PrattBridge with the DFPlayer on an ESP32 or ESP32-S3 opened `Serial1` on the core's default pins, which collide with the profile's button and load-cell pins. | medium | The profile names DFPlayer pins for the ESP32 family, and PrattBridge opens `Serial1` on them. |
| SelfTest busy-waited for five seconds, twice; the ESP8266's watchdog resets the board after about 3 s without a yield. | medium | It yields. |
| On STM32 every `EEPROM.write()` erases and rewrites a flash sector, so a `save` would freeze the board for tens of seconds, by the review's estimate. | medium | The core's buffered calls, with one erase at `commit()`. |
| Telemetry time stamps went negative after 24.9 days. | low | They are unsigned. |
| On the ESP32-C3 the sixth load-cell data pin was GPIO2, a strapping pin. On the C3 and the ESP8266 the button is the board's BOOT or FLASH button, and holding it through a reset starts the boot loader. | low (confirmed in part) | GPIO2 is no longer a data pin: five cells at most on a C3. The buttons stay where they are, on purpose. |
| The ESP32's LED pin, GPIO16, is taken by the PSRAM on WROVER modules. | low | GPIO13. |
| There is one copy of the settings record: a reset during `save` loses the previous calibration as well. | low | Not fixed; documented ([Persistence](API.md#persistence)). |
| `library.json` (PlatformIO) listed six of the eight examples and left out the LiquidCrystal dependency. | low | Completed. |

### A third review, of the fixes

The fixes above were reviewed in their turn, the same way: the changed code was split into the Arduino glue, the light engine, the structure and the application layer, each part was read for defects, and each finding went to a second check that tried to refute or reproduce it. That turned up 15 distinct findings, once duplicates between the parts are merged: 1 high (medium on checking), 4 medium and 10 low. None was refuted; 3 were confirmed in part. Two of the four medium ones were new defects that the previous round of fixes had brought in (the STM32 storage and the paced telemetry); one high and one medium finding showed that the flash limit could still be broken, two rounds after it was first claimed.

| Finding | Severity | What was done |
|---|---|---|
| The collapse flashed white twice in its first 320 ms. A member that had been pulsing just before, or the alarm, added enough changes to reach seven or eight in a second on single members. | high; medium on checking | One 120 ms white flash, then the red glow. The flash test now drives pushes that rise past the limit at four rates, with four shares of the load on a second member, with and without a 1.5 A limit (32 pushes), and an alarm raised 0.2 to 0.5 s after a collapse. Those tests fail on the old code. |
| The current limiter, one scale for the whole strip, followed a white flash on one member frame by frame, so every other member flashed with it; on the bridge with `PrattBridge`'s own 6 A budget a broken member's recoil flickered. | medium | The limiter cuts at once and lets go by at most 6/255 a frame. Tested on the bridge at 6 A with loads rising at three rates, and at 1.5 A through damage, collapse and heal. |
| When a sensor fault cleared over a wreck, the structure collapsed again, with the white flash and the crash, every time an intermittent cell came back: four flashes in a second, right after the fault's double blink. | medium | The wreck is shown as a wreck; `collapseSince()` keeps the time of the real collapse. Tested over five fault-and-clear rounds: one collapse event. |
| `BoardStorage` did not compile on STM32L0 and L1 chips: the core declares its buffered EEPROM calls only for chips without a data EEPROM, and the library's header is included by every sketch. | medium | Those chips write byte by byte, as an AVR does. Checked by compiling against stub headers on the desktop, not with the real core. |
| Telemetry never went out on ports whose `availableForWrite()` is a small constant: the Pico core's `Serial1` and `Serial2`, and EspSoftwareSerial on the ESP8266 and ESP32. | medium | `StreamPort` treats a stream that has never reported room for 32 bytes as one that cannot tell, which is written at once as before. Read against the cores' sources, not run on them. |
| A member that broke in the very tick in which a cell was lost turned the fault into a collapse; the sculpture then rested without ever showing the fault. Overloaded members could snap during that tick. | low | The fault stays on view and nothing snaps during a fault. Tested. |
| A member still under load when a heal ended was drawn for one frame with no pulse, and then raised a new warning. | low | It goes straight to the phase its load calls for. Tested. |
| An HX711 that came back after a dropout, or started after `begin()`, was trusted after three conversions; at gain 64 or 32 it needs five, as after power-up. | low | Five at those gains. Tested against the chip model; the test fails on the old code. |
| Software dimming booked the 0 to 15 µs left over between passes to the wrong pin state. | low (confirmed in part) | Counted in whole microseconds. Compiled for the Mega; no test covers it. |
| `Buzzer<pin>` gave Timer 1 back with its counter where the tone had left it; in the core's 8-bit PWM mode a count above 255 runs on to 65535, holding up `analogWrite()` on pin 10 (12 on a Mega) for up to a quarter of a second. | low (confirmed in part) | The counter is set to 0. Not testable in simavr, which reads the counter of a stopped timer as 0: the fix rests on the datasheet. |
| On a Teensy 2.0 (an ATmega32U4 with its own pin numbers) `Buzzer<9>` drove Timer 1's output on the wrong pin and stayed silent. | low | The Teensy 2.0 uses `tone()`, and counts as a small 5 V board. Compiled with the Leonardo's core and the Teensy macro set, not with the Teensy core. |
| ESP32-S2, C6, H2 and later chips got the classic ESP32's pins, some of which are flash, PSRAM or USB pins on them, or do not exist. | low (confirmed in part) | No defaults for those chips: the build stops with a message until the sketch names its pins. Checked against stub headers. |
| Legacy2021Hardware printed its calibration messages straight to the serial port, which could land in the middle of a telemetry line. | low | `Console::finishTelemetry()` is public, and the sketch calls it first. |
| Legacy2021Hardware's header advised running ClassicTriangle's direct mode on the 2021 pins, which cannot work there. | low | It now says how to switch this sketch to direct mode. |
| The Calibration example said ClassicTriangle reads the stored calibration; on a Leonardo or Micro it does not. | low | Corrected. |

The light, structure and HX711 fixes come with host tests that fail on the code before them. The fixes in the Arduino glue were compiled for the AVR boards and checked against stub headers for the others; the AVR parity and timer checks pass in simavr. These fixes cost 240 to 330 bytes of flash per sketch on an Uno; `ClassicTriangle` on a Leonardo now has 394 bytes to spare.

### What is left

The limitations that remain:

- **Nothing has run on a board, and CI has not run.** See [What this review could not check](#what-this-review-could-not-check).
- **One copy of the settings record.** A reset or power cut during the fraction of a second that `save` takes can leave it damaged; the sketch then starts with its built-in defaults. Note the numbers `status` prints after calibrating ([Persistence](API.md#persistence)).
- **Member rigidities within 100 : 1.** That is what is tested: with a third of the members 100 times stiffer than the rest, every verdict of the solver is right at every size. Further apart, 32-bit floats start to take sound trusses for mechanisms, the largest bridges first, and never the other way round: `begin()` can then refuse a sound truss with `kConfigUnstable`, and a damaged one that still stands can be shown collapsing ([Snap, redistribution and collapse](THEORY.md#snap-redistribution-and-collapse)).
- **Serial input next to a long strip.** On any AVR, bytes that arrive while a long strip is being written can be lost, because the UART holds only two. Resend a command that comes back "unknown" ([Pixel sinks](API.md#pixel-sinks)).
- **Very low software-dimmed brightness.** Plain LEDs on pins without PWM can still shimmer at very low levels when passes of `loop()` are long ([Pixel sinks](API.md#pixel-sinks)).

What the findings that were fixed only in part still leave:

- **Replies to typed commands**, and event lines, can still wait for the serial port; only the telemetry stream never does, and only on a port that reports how much room its send buffer has (one that cannot, such as SoftwareSerial or the Pico's `Serial1`, is written at once).
- **Pins.** On the ESP8266 two load-cell data pins are the default I2C pins (GPIO4, GPIO5); on the Leonardo and Micro the HX711 clock and the first data pin are (D2, D3). On the ESP32-C3 and the ESP8266 the button is the board's BOOT or FLASH button.
- **`millis()` on other boards with long strips.** The time that `millis()` loses while a long strip is written is put back on the Mega only, and measured there only, in simavr. The finding also names SAMD boards, where the strip library holds interrupts off in the same way; nothing has been done for them. There, and on the STM32, Teensy, Renesas and megaAVR boards, `millis()` next to a long strip is untested.

The first list, and the untested clock on the other boards, are also in the [changelog's known limitations](../CHANGELOG.md#known-limitations).

### What this review could not check

Nothing in version 3 has run on physical hardware yet. The AVR builds (Uno, Nano, Leonardo, Mega) were made locally. The megaAVR (Nano Every), ESP32, ESP8266, RP2040, SAMD, Renesas, nRF52/mbed, STM32 and Teensy builds exist only as CI jobs that have not run, so the code written for one family only, such as the ESP32 critical section, the ESP32 DFPlayer pins, the STM32 EEPROM calls and `BoardStorage::commit()` on the boards that emulate EEPROM in flash, has not even been compiled. The buzzer timer and `millis()` on the Mega were checked in simavr, a simulator, not on a board. Several findings and their fixes rest on how the board cores behave: `noInterrupts()` on the ESP32, `INPUT_PULLUP` on the ESP8266's GPIO16, `EEPROM.write()` and the buffered EEPROM calls on STM32, what `EEPROM.commit()` returns on the ESP32, ESP8266 and RP2040, and the default pins of `Serial1` on the ESP32. Until the CI jobs have compiled that code and a board has run it, those fixes are only as good as the reading of the cores behind them. The fixes of the [third review](#a-third-review-of-the-fixes) for the STM32L0 and L1, the other ESP32 chips and the Teensy 2.0 were checked only against stub headers on the desktop, and the Teensy 2.0 with the Leonardo's core: that shows the code is well-formed, not that it builds with those cores. [BRINGUP.md](BRINGUP.md) is the procedure for the first power-up.
