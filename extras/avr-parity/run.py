#!/usr/bin/env python3
"""Run the parity routine on the desktop and on a simulated ATmega2560 and compare.

The library is developed and unit-tested on a desktop machine, where `int` has 32 bits and
floating point comes from the CPU. On an 8-bit AVR `int` has 16 bits and floating point is a
software library. This script proves the two builds behave the same: it compiles
Parity/parity.h for both, runs the AVR binary in the simavr simulator, and compares the two
transcripts (integers exactly, decimals to within 1.5 units of the last printed digit: the
two builds may round a value that lies close to a half in opposite directions, and software
floating point on the AVR may differ from the desktop's in the last bit).

Requirements: a C++ compiler, simavr, and either arduino-cli with the arduino:avr core
(default) or a ready-made .elf passed with --elf.

    python3 extras/avr-parity/run.py
    python3 extras/avr-parity/run.py --elf build/Parity.ino.elf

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
NUMBER = re.compile(r"^-?\d+(\.\d+)?$")


def run(command, **kwargs):
    print("$", " ".join(str(part) for part in command), flush=True)
    return subprocess.run(command, check=True, **kwargs)


def host_transcript(work: pathlib.Path) -> list:
    compiler = shutil.which("c++") or shutil.which("g++") or shutil.which("clang++")
    if compiler is None:
        sys.exit("no C++ compiler found")
    sources = sorted(str(path) for path in (REPO / "src").rglob("*.cpp"))
    binary = work / "parity_host"
    run([compiler, "-std=c++11", "-O1", f"-I{REPO / 'src'}", str(HERE / "host_main.cpp"),
         *sources, "-o", str(binary)])
    output = subprocess.run([str(binary)], check=True, capture_output=True, text=True).stdout
    return [line.strip() for line in output.splitlines() if line.strip()]


def build_avr(work: pathlib.Path, fqbn: str) -> pathlib.Path:
    if shutil.which("arduino-cli") is None:
        sys.exit("arduino-cli not found: install it, or pass a prebuilt binary with --elf")
    build = work / "avr"
    run(["arduino-cli", "compile", "--fqbn", fqbn, "--library", str(REPO),
         "--build-path", str(build), str(HERE / "Parity")])
    elf = build / "Parity.ino.elf"
    if not elf.exists():
        sys.exit(f"build did not produce {elf}")
    return elf


def avr_transcript(elf: pathlib.Path, mcu: str, timeout: int) -> list:
    if shutil.which("simavr") is None:
        sys.exit("simavr not found (Debian/Ubuntu: apt install simavr)")
    command = ["simavr", "-m", mcu, "-f", "16000000", str(elf)]
    print("$", " ".join(command), flush=True)
    try:
        result = subprocess.run(command, capture_output=True, text=True, timeout=timeout)
        raw = result.stdout + result.stderr
    except subprocess.TimeoutExpired as expired:
        raw = (expired.stdout or b"").decode(errors="replace") if isinstance(
            expired.stdout, bytes) else (expired.stdout or "")
        print(f"simavr did not stop within {timeout} s; comparing what it printed", flush=True)
    lines = []
    for line in raw.splitlines():
        # simavr colours the UART output and shows the CR/LF of each line as "..".
        line = ANSI.sub("", line).rstrip(".").strip()
        if line:
            lines.append(line)
    # Keep only the program's own output (the simulator adds a few lines of its own).
    if "done" in lines:
        start = next((i for i, line in enumerate(lines) if line.startswith("parity ")), 0)
        lines = lines[start:lines.index("done") + 1]
    return lines


def same(host_token: str, avr_token: str) -> bool:
    if host_token == avr_token:
        return True
    if NUMBER.match(host_token) and NUMBER.match(avr_token) and "." in host_token:
        decimals = len(host_token.split(".")[1])
        return abs(float(host_token) - float(avr_token)) <= 1.5 * 10 ** -decimals
    return False


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--elf", type=pathlib.Path, help="prebuilt AVR binary of Parity.ino")
    parser.add_argument("--fqbn", default="arduino:avr:mega", help="board to build for")
    parser.add_argument("--mcu", default="atmega2560", help="simavr core to run it on")
    parser.add_argument("--timeout", type=int, default=300, help="seconds to give the simulator")
    args = parser.parse_args()

    with tempfile.TemporaryDirectory() as temp:
        work = pathlib.Path(temp)
        host = host_transcript(work)
        elf = args.elf if args.elf else build_avr(work, args.fqbn)
        avr = avr_transcript(elf, args.mcu, args.timeout)

    if not host or host[-1] != "done":
        print("the desktop build did not finish its transcript")
        return 1
    if not avr or avr[-1] != "done":
        print("the AVR build did not finish its transcript; it printed:")
        print("\n".join(avr[-15:]))
        return 1

    mismatches = 0
    for index in range(max(len(host), len(avr))):
        host_line = host[index] if index < len(host) else "<missing>"
        avr_line = avr[index] if index < len(avr) else "<missing>"
        host_tokens, avr_tokens = host_line.split(), avr_line.split()
        if len(host_tokens) != len(avr_tokens) or not all(
                same(h, a) for h, a in zip(host_tokens, avr_tokens)):
            mismatches += 1
            print(f"line {index + 1} differs\n  desktop: {host_line}\n  avr:     {avr_line}")

    print(f"{len(host)} lines compared, {mismatches} differ")
    if mismatches == 0:
        print(f"PASS: {args.mcu} and the desktop build agree")
    return 0 if mismatches == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
