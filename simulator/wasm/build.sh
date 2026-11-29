#!/usr/bin/env bash
# Build the firmware core as a WebAssembly module for the browser simulator.
#
# Needs clang with the wasm32 target, lld and wasi-libc. On Debian / Ubuntu:
#   sudo apt install clang lld wasi-libc libclang-rt-18-dev-wasm32
#
# The result (itruss_sim.wasm, about 46 KB) is committed, so the simulator works straight
# from a checkout or from GitHub Pages without a build step. Re-run this after changing
# anything in src/ or sim_api.cpp.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
cxx="${CXX:-clang++}"

# The library's own sources, minus the Arduino glue and the parts a browser has no use for.
sources=(
  "$here/sim_api.cpp"
  "$repo"/src/itruss/core/*.cpp
  "$repo/src/itruss/drivers/LoadCell.cpp"
  "$repo/src/itruss/app/StatusDisplay.cpp"
  "$repo/src/itruss/app/Text.cpp"
)

# C++11, like the boards: the browser must not be the only place where newer C++ compiles.
"$cxx" --target=wasm32-wasi -std=c++11 -O2 \
  -fno-exceptions -fno-rtti -nostdlib++ -mexec-model=reactor \
  -Wall -Wextra -Wno-unused-parameter \
  -I"$repo/src" \
  -Wl,--strip-all -Wl,-z,stack-size=65536 \
  "${sources[@]}" -o "$here/itruss_sim.wasm"

ls -l "$here/itruss_sim.wasm"
