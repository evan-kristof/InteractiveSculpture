#!/usr/bin/env python3
"""Run TimerCheck on a simulated Uno and Mega and check what it reports.

The Arduino glue of the library uses two AVR timer tricks that the desktop tests cannot see:
Buzzer<pin> lets Timer 1 make the tone in hardware, and NeoPixelSink puts back the time that
millis() loses while a long LED strip is written with interrupts off. TimerCheck.ino measures
both in the simavr simulator; this script builds it, runs it and judges the numbers.

Requirements: simavr, and either arduino-cli with the arduino:avr core and the Adafruit
NeoPixel library (default), or ready-made .elf files passed with --uno and --mega.

    python3 extras/avr-timers/run.py
    python3 extras/avr-timers/run.py --uno build/uno/TimerCheck.ino.elf --mega build/mega/TimerCheck.ino.elf

SPDX-License-Identifier: MIT
"""

import argparse
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent.parent
ANSI = re.compile(r"\x1b\[[0-9;]*m")
TONE = re.compile(r"^tone (\d+) Hz: (\d+) edges, expected (\d+)$")
CLOCK = re.compile(r"^50 frames of 230 LEDs: real (\d+) ms, millis\(\) (\d+) ms$")


def build(work: pathlib.Path, fqbn: str) -> pathlib.Path:
    if shutil.which("arduino-cli") is None:
        sys.exit("arduino-cli not found: install it, or pass prebuilt binaries with --uno/--mega")
    out = work / fqbn.replace(":", "_")
    command = ["arduino-cli", "compile", "--fqbn", fqbn, "--library", str(REPO),
               "--build-path", str(out), str(HERE / "TimerCheck")]
    print("$", " ".join(command), flush=True)
    subprocess.run(command, check=True)
    return out / "TimerCheck.ino.elf"


def simulate(elf: pathlib.Path, mcu: str) -> list:
    if shutil.which("simavr") is None:
        sys.exit("simavr not found (Debian/Ubuntu: apt install simavr)")
    command = ["simavr", "-m", mcu, "-f", "16000000", str(elf)]
    print("$", " ".join(command), flush=True)
    result = subprocess.run(command, capture_output=True, text=True, timeout=900)
    lines = []
    for line in (result.stdout + result.stderr).splitlines():
        line = ANSI.sub("", line).rstrip(".").strip()  # simavr shows CR/LF as ".."
        if line:
            lines.append(line)
    return lines


def judge(name: str, lines: list, mega: bool) -> int:
    failures = 0

    def check(ok: bool, what: str) -> None:
        nonlocal failures
        print(f"  {'ok  ' if ok else 'FAIL'} {what}")
        failures += 0 if ok else 1

    print(name)
    tones = [TONE.match(line) for line in lines]
    tones = [m for m in tones if m]
    check(len(tones) == 4, f"four tones measured ({len(tones)})")
    for m in tones:
        hertz, edges, expected = (int(g) for g in m.groups())
        check(abs(edges - expected) <= 2, f"{hertz} Hz: {edges} edges in 98 ms, expected {expected}")
    check("timer 1 given back: yes" in lines, "Timer 1 restored after the sound")
    check("silent after: yes" in lines, "pin quiet after the sound")
    if mega:
        clocks = [CLOCK.match(line) for line in lines]
        clocks = [m for m in clocks if m]
        check(len(clocks) == 1, "clock measured")
        for m in clocks:
            real, counted = (int(g) for g in m.groups())
            check(abs(counted - real) <= real // 100 + 2,
                  f"millis() {counted} ms against {real} ms of simulated time")
    check(bool(lines) and lines[-1] == "done" or "done" in lines, "ran to the end")
    return failures


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--uno", type=pathlib.Path, help="prebuilt TimerCheck for arduino:avr:uno")
    parser.add_argument("--mega", type=pathlib.Path, help="prebuilt TimerCheck for arduino:avr:mega")
    args = parser.parse_args()

    failures = 0
    with tempfile.TemporaryDirectory() as temp:
        work = pathlib.Path(temp)
        uno = args.uno if args.uno else build(work, "arduino:avr:uno")
        mega = args.mega if args.mega else build(work, "arduino:avr:mega")
        failures += judge("Uno (ATmega328P), buzzer on pin 9", simulate(uno, "atmega328p"), False)
        failures += judge("Mega (ATmega2560), buzzer on pin 11", simulate(mega, "atmega2560"), True)
    print("PASS" if failures == 0 else f"{failures} checks failed")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
