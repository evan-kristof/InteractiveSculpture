/**
 * main.js - the simulator page.
 *
 *   firmware (WebAssembly)  ->  twin (mechanics)  ->  scene (picture) + hud (text) + audio
 *
 * Three ways to run it:
 *   interactive   drag a joint to push or pull on it, click a hanger to add a weight
 *   demo          the scripted sequence of the README video ("Play demo")
 *   offline       ?render=1: no clock of its own; tools/render steps it frame by frame
 *
 * SPDX-License-Identifier: MIT
 */
import * as THREE from 'three';
import { OrbitControls } from 'three/addons/controls/OrbitControls.js';
import { AudioPlayer } from './audio.js';
import { Firmware, PRESETS } from './firmware.js';
import { Hud } from './hud.js';
import { DEMO_LENGTH, DEMO_PRESET, Scenario } from './scenario.js';
import { SculptureScene } from './scene.js';
import { Twin } from './twin.js';

const params = new URLSearchParams(location.search);
const offline = params.has('render');
const size = {
  width: Number(params.get('w')) || window.innerWidth,
  height: Number(params.get('h')) || window.innerHeight,
};

const canvas = document.getElementById('view');
const firmware = await Firmware.load();
const scene = new SculptureScene(canvas, {
  width: size.width,
  height: size.height,
  pixelRatio: offline ? 1 : Math.min(2, window.devicePixelRatio),
  quality: params.get('quality') ?? 'high',
  tone: params.get('tone'),
  off: params.get('off') ?? '',
  exposure: Number(params.get('exposure')) || undefined,
});
const hud = new Hud(document.getElementById('hud'));
const audio = new AudioPlayer();
const scenario = new Scenario();
let twin = null;

/** Start (or restart) one of the built-in sculptures. */
function load(preset, { bootSweep = true, demo = false } = {}) {
  firmware.init(preset, { bootSweep, seed: 1 });
  twin = new Twin(firmware, { floorY: -0.46 });  // the floor, seen from the bottom chord
  if (demo) scenario.start({ firmware, twin, hud });
  scene.build(firmware, twin);
  window.sim.twin = twin;
}

/** Everything that made a noise during the last step, for the page's speakers or the mixer. */
let heard = [];

/** Advance everything by dt seconds and (unless draw is false) draw one frame. */
function advance(dt, draw = true) {
  scenario.update(dt, { twin, scene, hud });
  for (let k = 0; k < firmware.loads.length; k++) firmware.setLoad(k, twin.appliedLoad(k));
  firmware.step(dt * 1000);
  const events = firmware.takeEvents();
  twin.handle(events);
  twin.update(dt);

  for (const event of events) {
    if (event.type !== 4) continue;  // SNAP: sparks fly from the break
    const state = firmware.member(event.index);
    const at = scene.memberPoint(firmware, twin, event.index, state.breakAt);
    scene.burst(at.x, at.y, at.z, 70, event.value === 1 ? [3.2, 3.6, 5.0] : [5.0, 3.2, 1.6]);
  }
  heard = [
    ...firmware.takeSounds().map((s) => ({ kind: 'firmware', id: s.sound, intensity: s.intensity, place: s.place })),
    ...twin.takeImpacts().map((i) => ({ kind: 'foley', id: i.type, intensity: i.strength, place: i.place })),
  ];

  scene.update(firmware, twin, dt);
  scene.aim(twin.shake);  // before the overlay projects its tags onto the screen
  hud.handle(events, firmware, twin, scene, size);
  hud.update(firmware, twin, scene, dt, size);
  if (draw) scene.render(twin.shake);
  return events;
}

window.sim = { firmware, twin, scene, hud, scenario, advance, load, THREE };

// ---- offline rendering (tools/render) ---------------------------------------------------------
if (offline) {
  const fps = Number(params.get('fps')) || 30;
  document.body.classList.add('offline');
  let frame = 0;
  window.demo = {
    fps,
    frames: Math.round(DEMO_LENGTH * fps),
    /** Prepare the scripted demo. Deterministic: the same frames every time. */
    start() {
      load(DEMO_PRESET, { demo: true });
      scene.render(0);  // a throwaway frame: compiles the shaders before the first real one
      frame = 0;
      return { fps, frames: this.frames };
    },
    /**
     * Step one frame; returns what was heard during it. With draw = false the frame is
     * simulated but not rendered (used to fast-forward to the start of a shard).
     */
    step(draw = true) {
      advance(1 / fps, draw);
      const time = frame / fps;
      frame++;
      return heard.map((h) => ({ t: time, ...h }));
    },
  };
  load(Number(params.get('preset') ?? DEMO_PRESET), { bootSweep: !params.has('noboot') });
  window.simReady = true;
} else {
  // ---- interactive page --------------------------------------------------------------------
  load(Number(params.get('preset') ?? DEMO_PRESET));
  const controls = new OrbitControls(scene.camera, canvas);
  controls.enableDamping = true;
  controls.maxPolarAngle = Math.PI * 0.495;
  controls.minDistance = 0.8;
  controls.maxDistance = 9;
  const frameCamera = () => {
    scene.camera.position.copy(scene.cameraBase.position);
    controls.target.copy(scene.cameraBase.target);
    controls.update();
  };
  frameCamera();
  scene.freeCamera = true;

  buildControls();
  setupPointer(controls);

  let last = performance.now();
  const loop = (now) => {
    const dt = Math.min(0.05, (now - last) / 1000);
    last = now;
    scene.freeCamera = !scenario.active;
    controls.enabled = !scenario.active && !dragging;
    if (!scenario.active) controls.update();
    advance(dt);
    audio.play(heard);
    requestAnimationFrame(loop);
  };
  requestAnimationFrame(loop);

  window.addEventListener('resize', () => {
    size.width = window.innerWidth;
    size.height = window.innerHeight;
    scene.resize(size.width, size.height);
  });
  window.simReady = true;

  function buildControls() {
    const bar = document.getElementById('controls');
    const select = bar.querySelector('#preset');
    for (const preset of PRESETS) {
      const option = document.createElement('option');
      option.value = preset.id;
      option.textContent = `${preset.name} (${preset.note})`;
      select.appendChild(option);
    }
    select.value = String(firmware.preset);
    select.addEventListener('change', () => {
      scenario.stop(hud);
      hud.setVisible({ title: true, panel: true, legend: true, tags: true });
      load(Number(select.value));
      frameCamera();
    });
    bar.querySelector('#demo').addEventListener('click', async () => {
      await audio.unlock();
      select.value = String(DEMO_PRESET);
      load(DEMO_PRESET, { demo: true });
    });
    bar.querySelector('#reset').addEventListener('click', () => {
      scenario.stop(hud);
      hud.setVisible({ title: true, panel: true, legend: true, tags: true });
      load(firmware.preset);
      frameCamera();
    });
    bar.querySelector('#palette').addEventListener('change', (event) => firmware.setPalette(Number(event.target.value)));
    bar.querySelector('#snap').addEventListener('change', (event) => firmware.setSnapEnabled(event.target.checked));
    bar.querySelector('#sound').addEventListener('change', async (event) => {
      if (event.target.checked) await audio.unlock();
      audio.enabled = event.target.checked;
    });
  }
}

// ---- pushing and pulling with the pointer -------------------------------------------------------
let dragging = null;

function setupPointer() {
  const pick = (event) => {
    // The load point nearest to the pointer, if it is close enough.
    let best = null;
    const seen = new Set();
    firmware.loads.forEach((load) => {
      if (seen.has(load.joint)) return;
      seen.add(load.joint);
      const p = scene.project(scene.jointPoint(twin, load.joint), size.width, size.height);
      const distance = Math.hypot(p.x - event.clientX, p.y - event.clientY);
      if (distance < 70 && (!best || distance < best.distance)) best = { joint: load.joint, distance };
    });
    return best;
  };

  canvas.addEventListener('pointerdown', async (event) => {
    if (scenario.active) return;
    const hit = pick(event);
    if (!hit) return;
    await audio.unlock();
    dragging = { joint: hit.joint, x: event.clientX, y: event.clientY, moved: false, shift: event.shiftKey };
    canvas.setPointerCapture(event.pointerId);
    event.stopPropagation();
  }, true);

  canvas.addEventListener('pointermove', (event) => {
    if (!dragging) {
      canvas.style.cursor = !scenario.active && pick(event) ? 'grab' : '';
      return;
    }
    const dx = event.clientX - dragging.x;
    const dy = event.clientY - dragging.y;
    if (Math.hypot(dx, dy) > 5) dragging.moved = true;
    // 200 px of drag = the load that takes the structure to its limit.
    const scale = twin.fullScaleLoad / 200;
    firmware.loads.forEach((load, k) => {
      if (load.joint !== dragging.joint) return;
      // Screen y grows downwards; a load's direction is given with y up.
      twin.setManualLoad(k, (dx * load.dx - dy * load.dy) * scale);
    });
  });

  const release = (event) => {
    if (!dragging) return;
    firmware.loads.forEach((load, k) => {
      if (load.joint !== dragging.joint) return;
      twin.setManualLoad(k, 0);
      // A click without a drag hangs a weight on that hanger (shift-click takes one off).
      if (!dragging.moved && load.dy < -0.9) {
        if (dragging.shift || event.shiftKey) twin.unhang(k, twin.weights.filter((w) => w.load === k && w.state === 'hung').pop());
        else twin.hang(k, 4);
      }
    });
    dragging = null;
  };
  canvas.addEventListener('pointerup', release);
  canvas.addEventListener('pointercancel', release);
}
