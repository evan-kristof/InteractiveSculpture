# Contributing

Thank you for helping. The most valuable contributions right now, in order:

1. **Reports from real hardware.** Version 3 has been verified in simulation and by tests, not yet on a sculpture. If you build one, work through [docs/BRINGUP.md](docs/BRINGUP.md) and open an issue with what you saw at each step, good or bad. Board, load cells, LED strip and supply matter; photos help.
2. **Board profiles** for boards that are not in [`BoardProfile.h`](src/itruss/boards/BoardProfile.h).
3. **Recorded sounds** to replace the synthesised pack ([docs/SOUND.md](docs/SOUND.md)). They must be your own recordings, offered under the MIT licence.
4. Anything in [docs/IDEAS.md](docs/IDEAS.md).

## Before you open a pull request

Run the unit tests:

```bash
cmake -S tests -B build/tests
```

```bash
cmake --build build/tests
```

```bash
ctest --test-dir build/tests --output-on-failure
```

`ctest` runs two test programs, and both must pass: `itruss_tests`, with all 162 cases, and `itruss_tests_small`, the 27 truss and solver cases again with the solver built as on the boards with 2 KB of RAM (without pivoting). Both builds of the library use `-Werror`, and CI builds them with GCC and with Clang, so a new warning in the library, from either compiler, fails the build. [tests/README.md](tests/README.md#host-unit-tests) has the details.

Compile the examples for at least one small board and one large one, for instance with arduino-cli:

```bash
arduino-cli compile --fqbn arduino:avr:uno --library . examples/ClassicTriangle
```

```bash
arduino-cli compile --fqbn arduino:avr:mega --library . examples/PrattBridge
```

If you changed fixed-point code, or anything under `src/itruss/arduino` (the buzzer, `NeoPixelSink`), run the two checks that put the AVR build in the simavr simulator as well. Both need simavr and arduino-cli with the `arduino:avr` core; the timer check also needs the Adafruit NeoPixel library. See [AVR parity check](tests/README.md#avr-parity-check) and [AVR timer check](tests/README.md#avr-timer-check).

```bash
python3 extras/avr-parity/run.py
```

```bash
python3 extras/avr-timers/run.py
```

If you changed anything under `src/`, rebuild the simulator's module (`simulator/wasm/build.sh`) and commit the result with your change. CI runs all of this again, for 18 boards.

## Rules the code follows

These keep the library usable on a board with 2 KB of RAM, and testable without one. [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) explains each.

- C++11 (the simulator's module is built as C++11 too). No heap, no STL, no exceptions, no RTTI, no `String`.
- Nothing blocks. No `delay()`, no loop that waits for hardware. Functions take the current time as an argument. Two exceptions: the console writes a reply to a command (the readings `watch` prints included) or an event line at once, which may wait for the serial port, as may the end of a telemetry line that it interrupts; and `Settings::save()` and `erase()` take as long as the board's EEPROM or flash needs for the write. The telemetry stream itself never waits, on any port that reports the room in its send buffer (`TextPort::writeRoom()`).
- `src/itruss/core` does not include `Arduino.h`. Hardware is reached through the interfaces in `drivers/Hal.h`.
- Text and tables go into flash (`ITRUSS_STR`, `ITRUSS_FLASH`).
- Every behaviour has a test. A bug fix comes with the test that would have caught it.
- No effect may flash more than three times in any second, on the sculpture as a whole or on any one member (see the note in [`LightEngine.cpp`](src/itruss/core/LightEngine.cpp)); the test measures every effect on every member.
- Formatting: `.clang-format` in the repository root. Comments say why, in plain sentences.

## Reporting a bug

Use the bug report template. Include the board, the sketch, the output of the `status` console command if you have a console, and what the LEDs did. A telemetry capture (`stream 100` for a few seconds) is the best bug report there is: it holds the loads the sculpture saw (`L`, or the member forces `F` in direct mode), which can be fed back through `injectLoads()` or `injectMemberForces()` to replay what happened.

## Licence

By contributing you agree that your contribution is licensed under the [MIT licence](LICENSE) of this repository.
