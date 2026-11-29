/**
 * main.js - glue: firmware (WebAssembly) -> twin (mechanics) -> scene (picture).
 * SPDX-License-Identifier: MIT
 */
import * as THREE from 'three';
import { Firmware } from './firmware.js';
import { SculptureScene } from './scene.js';
import { Twin } from './twin.js';

const params = new URLSearchParams(location.search);
const offline = params.has('render');
const width = Number(params.get('w')) || window.innerWidth;
const height = Number(params.get('h')) || window.innerHeight;

const canvas = document.getElementById('view');
const firmware = await Firmware.load();
const preset = Number(params.get('preset') ?? 3);
firmware.init(preset, { bootSweep: !params.has('noboot') });

const scene = new SculptureScene(canvas, { width, height, pixelRatio: offline ? 1 : Math.min(2, window.devicePixelRatio), quality: params.get('quality') ?? 'high', tone: params.get('tone'), off: params.get('off') ?? '', exposure: Number(params.get('exposure')) || undefined });
const twin = new Twin(firmware, { floorY: -0.46 });  // the floor, seen from the bottom chord
scene.build(firmware, twin);

/** Advance everything by dt seconds and draw one frame. */
function advance(dt) {
  for (let k = 0; k < firmware.loads.length; k++) firmware.setLoad(k, twin.appliedLoad(k));
  firmware.step(dt * 1000);
  const events = firmware.takeEvents();
  twin.handle(events);
  twin.update(dt);
  scene.update(firmware, twin, dt);
  scene.render(twin.shake);
  return events;
}

/** Block until the GPU has really drawn everything (offline rendering and timing). */
function flush() { scene.renderer.getContext().finish(); }

window.sim = { firmware, twin, scene, advance, flush, THREE };
window.simReady = true;

if (!offline) {
  let last = performance.now();
  const loop = (now) => {
    advance(Math.min(0.05, (now - last) / 1000));
    last = now;
    requestAnimationFrame(loop);
  };
  requestAnimationFrame(loop);
  window.addEventListener('resize', () => scene.resize(window.innerWidth, window.innerHeight));
}
