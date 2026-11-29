# Changelog

All notable changes to this project are recorded here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses [semantic versioning](https://semver.org/).

## [3.0.0] - unreleased

A rewrite. The 2020 and 2021 sketches are kept, unmodified, in `extras/legacy`; [docs/REVIEW.md](docs/REVIEW.md) lists what was wrong with them and what replaced each part.

### Added

- **Arduino library layout** (`library.properties`, `src/`, `examples/`): installable from a ZIP, usable from the Arduino IDE, arduino-cli and PlatformIO.
- **Structural model.** A planar truss is described with joints, members, supports and load points; a direct-stiffness solver turns a few load cells into the force in every member. Presets for a triangle and for Warren, Pratt and Howe bridges.
- **Load estimation** by least squares from load cells in members, at load points, or both, with a check that the sensors can actually determine the loads.
- **Virtual failure.** Tension and buckling capacity per member; warning, critical, snap, redistribution of load, collapse and self-healing, as a state machine with events.
- **Light engine** for addressable strips and plain LEDs: tension and compression colours, utilization as brightness and heat, flow animation, warning pulse, snap, collapse and heal effects, attract mode, four palettes, gamma correction, a current limiter. No effect flashes more than three times a second.
- **Sound engine**: event sounds plus creaking that follows the change of load. Sinks for a buzzer and for a DFPlayer Mini. A synthesised sample pack in `extras/sounds`, with the script that generates it.
- **Non-blocking HX711 driver** for banks of amplifiers on a shared or individual clock, with timeouts and fault classification (missing, railed, frozen), median and low-pass filtering, tare, per-cell calibration and zero tracking.
- **Board profiles** for AVR, megaAVR, Renesas (Uno R4), SAMD, nRF52, ESP32, ESP8266, RP2040, Teensy and STM32.
- **Serial console** with JSON telemetry; **settings** stored in EEPROM with a checksum; **LCD status display**.
- **Examples**: Minimal, ClassicTriangle, TwoCellTriangle, PrattBridge, SimulatedDemo, Calibration, SelfTest, Legacy2021Hardware.
- **Browser simulator**: the firmware compiled to WebAssembly, a 3D scene, a scripted demo, and tools that render the demo video frame by frame and mix its soundtrack.
- **Tests**: 127 host test cases under AddressSanitizer and UBSan; a parity check that runs the AVR build in simavr and compares it with the desktop build; a CI workflow that compiles the examples for 18 boards.
- **Documentation** in `docs/`.

### Changed

- The default colours are red for tension and blue for compression (red and green are hard to tell apart for many colour-blind people). The original red and green are available as the `Classic` palette.
- Tension is positive everywhere.
- The legacy sketches moved from `2020 Code/` and `2021 Code/` to `extras/legacy/2020` and `extras/legacy/2021`.

### Fixed

Relative to the 2021 sketch, among others: LED brightness that could not follow the force (integer `map()`, `analogWrite()` on pins without PWM), all load cells driving the same two LEDs, a sketch that hung when a sensor was missing, 500 ms of `delay()` per cell per loop, a single calibration factor shared by all cells and lost at power-off. Details in [docs/REVIEW.md](docs/REVIEW.md).

### Known limitations

- Version 3 has not yet been run on a physical sculpture. See [docs/BRINGUP.md](docs/BRINGUP.md).
- Boards other than AVR have been type-checked but not yet compiled by CI.
- The sample pack is synthesised and was tuned by measurement, not by ear.

## [2.0] - 2021

The 2021 capstone build by Omar Waked, with modifications by Evan Snow: three load cells (HX711), tension and compression LEDs, a 16 x 2 LCD and a calibration button, on an Arduino Mega. Preserved in `extras/legacy/2021`.

## [1.0] - 2020

The first sketch, by Chris Larson: one load cell and two LEDs. Preserved in `extras/legacy/2020`.
