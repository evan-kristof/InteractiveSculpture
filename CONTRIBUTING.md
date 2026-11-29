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

Compile the examples for at least one small board and one large one, for instance with arduino-cli:

```bash
arduino-cli compile --fqbn arduino:avr:uno --library . examples/ClassicTriangle
```

```bash
arduino-cli compile --fqbn arduino:avr:mega --library . examples/PrattBridge
```

If you changed anything under `src/`, rebuild the simulator's module (`simulator/wasm/build.sh`) and commit the result with your change. CI runs all of this again, for 18 boards.

## Rules the code follows

These keep the library usable on a board with 2 kB of RAM, and testable without one. [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) explains each.

- C++11. No heap, no STL, no exceptions, no RTTI, no `String`.
- Nothing blocks. No `delay()`, no loop that waits for hardware. Functions take the current time as an argument.
- `src/itruss/core` does not include `Arduino.h`. Hardware is reached through the interfaces in `drivers/Hal.h`.
- Text and tables go into flash (`ITRUSS_STR`, `ITRUSS_FLASH`).
- Every behaviour has a test. A bug fix comes with the test that would have caught it.
- No effect may flash a large part of the sculpture more than three times a second (see the note in [`LightEngine.cpp`](src/itruss/core/LightEngine.cpp)); there is a test for that too.
- Formatting: `.clang-format` in the repository root. Comments say why, in plain sentences.

## Reporting a bug

Use the bug report template. Include the board, the sketch, the output of the `status` console command if you have a console, and what the LEDs did. A telemetry capture (`stream 100` for a few seconds) is the best bug report there is, because it can be replayed.

## Licence

By contributing you agree that your contribution is licensed under the [MIT licence](LICENSE) of this repository.
