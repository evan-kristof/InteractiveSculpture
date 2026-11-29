#!/usr/bin/env node
/**
 * smoke.mjs - checks the built firmware module without a browser.
 *
 *   node simulator/wasm/smoke.mjs
 *
 * Loads itruss_sim.wasm the way the page does and walks the bridge through its life:
 * rest, load, overload, collapse, heal. CI runs this after rebuilding the module, so a
 * change in src/ that breaks the simulator's interface is caught there.
 *
 * SPDX-License-Identifier: MIT
 */
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { Firmware, PRESETS, State } from '../js/firmware.js';

const bytes = fs.readFileSync(new URL('./itruss_sim.wasm', import.meta.url));
const module = await WebAssembly.compile(bytes);
assert.equal(WebAssembly.Module.imports(module).length, 0, 'the module must not import anything');
const { exports } = await WebAssembly.instantiate(module, {});
if (exports._initialize) exports._initialize();
const firmware = new Firmware(exports);

const run = (milliseconds) => { for (let t = 0; t < milliseconds; t += 20) firmware.step(20); };
const lit = () => firmware.pixels.reduce((sum, value) => sum + value, 0);

// Every built-in sculpture must start without a configuration error.
for (const preset of PRESETS) {
  assert.equal(firmware.init(preset.id, { bootSweep: false }), 0, `${preset.name}: configuration error`);
  assert.ok(firmware.members.length >= 3 && firmware.pixelCount > 0, `${preset.name}: empty`);
}

// The cross-braced Pratt bridge of the demo.
assert.equal(firmware.init(3, { bootSweep: false }), 0);
assert.equal(firmware.joints.length, 12);
assert.equal(firmware.members.length, 23);
assert.equal(firmware.loads.length, 5);
run(1500);
assert.equal(firmware.state, State.REST);
const resting = lit();

// A moderate load at mid-span: the structure wakes up, the load is recovered from the
// simulated load cells, the members light up, nothing breaks.
for (let m = 0; m < 23; m++) firmware.setCapacity(m, 60, 40);
firmware.setLoad(2, 12);
run(3000);
assert.equal(firmware.state, State.ACTIVE);
assert.ok(Math.abs(firmware.loadEstimate(2) - 12) < 0.3, `load estimate ${firmware.loadEstimate(2)}`);
assert.ok(firmware.peakUtilization > 0.05 && firmware.peakUtilization < 1, `utilization ${firmware.peakUtilization}`);
assert.equal(firmware.brokenCount, 0);
assert.ok(lit() > resting * 3, 'the LEDs should be brighter under load');
assert.ok(firmware.takeEvents().length > 0 && firmware.lcd()[0].startsWith('M'));

// Bottom chord in tension, top chord in compression: the sign convention.
assert.ok(firmware.member(2).force > 0 && firmware.member(7).force < 0);

// The same load on a much weaker structure: members fail until nothing is left to carry it.
for (let m = 0; m < 23; m++) firmware.setCapacity(m, 3, 2);
run(4000);
assert.ok(firmware.brokenCount > 0, 'nothing snapped');
assert.equal(firmware.state, State.COLLAPSED);

// Hands off: it heals and comes to rest.
firmware.setLoad(2, 0);
run(15000);
assert.equal(firmware.brokenCount, 0);
assert.equal(firmware.state, State.REST);

console.log(`simulator module ok: ${bytes.length} bytes, ${PRESETS.length} sculptures, load, collapse and heal`);
