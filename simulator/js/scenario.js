/**
 * scenario.js - the scripted demonstration (the "Play demo" button and the README video).
 *
 * The script only does what a visitor could do: hang weights on the five hangers and take
 * them off again. Everything that follows - which members light up, when a brace gives way,
 * the collapse, the recovery - is the firmware reacting.
 *
 * The capacities below are chosen with the influence matrix so that the story unfolds in
 * steps (see docs/SIMULATOR.md): a slender cross-brace buckles first, its partner takes
 * over, and a last small weight breaks that too.
 *
 * SPDX-License-Identifier: MIT
 */
import * as THREE from 'three';

export const DEMO_PRESET = 3;   // cross-braced Pratt bridge
export const DEMO_LENGTH = 54;  // seconds

/** Virtual member strengths for the demo, in pounds: [tension, compression]. */
export function applyDemoCapacities(firmware) {
  const chord = [60, 48];
  const post = [60, 40];
  const vertical = [40, 30];
  const outerDiagonal = [44, 22];
  const slenderBrace = [16, 6.5];  // thin rods in the two centre panels: weak in compression
  const byMember = [
    chord, chord, chord, chord, chord, chord,   // 0-5   bottom chord
    chord, chord, chord, chord,                 // 6-9   top chord
    post, post,                                 // 10-11 end posts
    vertical, vertical, vertical, vertical, vertical,  // 12-16
    outerDiagonal, slenderBrace, slenderBrace, outerDiagonal,  // 17-20 diagonals
    slenderBrace, slenderBrace,                 // 21-22 cross braces
  ];
  byMember.forEach(([tension, compression], m) => firmware.setCapacity(m, tension, compression));
}

const V = (x, y, z) => new THREE.Vector3(x, y, z);

/** Camera keyframes. `cut` jumps instead of gliding from the previous key. */
const CAMERA = [
  { t: 0.0, position: V(0.0, 1.30, 5.3), target: V(0, 0.55, 0), fov: 27 },
  { t: 5.0, position: V(-0.7, 1.00, 4.1), target: V(0, 0.50, 0), fov: 27 },
  { t: 11.0, position: V(-1.7, 0.86, 3.3), target: V(0.05, 0.50, 0), fov: 28 },
  { t: 20.0, position: V(1.4, 0.78, 3.4), target: V(0, 0.50, 0), fov: 28 },
  { t: 25.6, position: V(0.9, 0.74, 3.2), target: V(-0.05, 0.52, 0), fov: 28 },
  { t: 25.9, position: V(-0.72, 0.80, 1.75), target: V(-0.13, 0.60, 0), fov: 33, cut: true },
  { t: 32.6, position: V(-0.40, 0.76, 1.85), target: V(-0.10, 0.60, 0), fov: 33 },
  { t: 32.9, position: V(-2.0, 0.52, 3.5), target: V(0, 0.42, 0), fov: 30, cut: true },
  { t: 40.0, position: V(-1.5, 0.62, 3.9), target: V(0, 0.44, 0), fov: 30 },
  { t: 45.5, position: V(0.0, 0.85, 4.2), target: V(0, 0.50, 0), fov: 28 },
  { t: 54.0, position: V(1.3, 0.95, 4.0), target: V(0, 0.52, 0), fov: 28 },
];

/** Captions: [from, to, text]. */
const CAPTIONS = [
  [5.6, 10.8, 'Hang a weight. Load cells feel it, and a structural solver works out the force in every member.'],
  [11.6, 19.4, 'Move it, and the load takes a different path. Watch the centre diagonals swap tension for compression.'],
  [20.6, 25.4, 'Close to its limit a member starts to pulse, and the structure begins to creak.'],
  [27.9, 32.6, 'Too much: a slender brace buckles. Its partner takes over the load.'],
  [35.2, 39.6, 'One more, and there is no other path. Collapse - in light and sound; the real steel never feels it.'],
  [41.6, 45.4, 'Let go, and it welds itself back together.'],
];

/**
 * What happens when. `hang` and `take` are the only inputs to the structure.
 * Loads are numbered 0..4 from the left hanger to the right one.
 */
const CUES = [
  { t: 5.2, hang: [2, 12], from: 1 },      // 12 lb at mid-span
  { t: 11.4, take: 2 },
  { t: 11.8, hang: [1, 12], from: -1 },    // ... moved one hanger to the left
  { t: 15.2, take: 1 },
  { t: 15.6, hang: [3, 12], from: 1 },     // ... then to the right of centre
  { t: 18.6, take: 3 },
  { t: 19.0, hang: [2, 12], from: -1 },    // ... and back to the middle
  { t: 20.4, hang: [2, 4], from: 1 },      // 16 lb: the braces reach 79 % and start to pulse
  { t: 26.6, hang: [3, 6], from: 1 },      // 6 lb beside it: the left brace buckles
  { t: 33.6, hang: [2, 4], from: -1 },     // 4 lb more: its partner ruptures, nothing is left
  { t: 38.6, take: 'all' },                // hands off: 2.5 s later the firmware heals itself
  { t: 47.3, hang: [2, 5], from: 1 },      // and it is ready for the next visitor
];

function smooth(t) { return t * t * (3 - 2 * t); }

export class Scenario {
  constructor() {
    this.time = 0;
    this.next = 0;
    this.active = false;
  }

  /** Reset the sculpture for the demo and start the clock. */
  start({ firmware, twin, hud }) {
    applyDemoCapacities(firmware);
    twin.reset();
    this.time = 0;
    this.next = 0;
    this.active = true;
    hud.setCaption('');
    hud.setVisible({ title: false, panel: false, legend: false, tags: false }, 0);  // the film opens on the sculpture alone
  }

  stop(hud) {
    this.active = false;
    hud.setCaption('');
    hud.setCard(null);
  }

  /** Advance the script by dt seconds. Call before the firmware is stepped. */
  update(dt, { twin, scene, hud }) {
    if (!this.active) return;
    this.time += dt;
    const t = this.time;

    while (this.next < CUES.length && CUES[this.next].t <= t) {
      const cue = CUES[this.next++];
      if (cue.hang) twin.hang(cue.hang[0], cue.hang[1], { from: cue.from ?? 1 });
      if (cue.take === 'all') {
        for (let k = 0; k < twin.fw.loads.length; k++) twin.unhang(k);
      } else if (cue.take !== undefined) {
        twin.unhang(cue.take);
      }
    }

    // Camera: glide between keyframes, with a slow drift so it never sits perfectly still.
    let i = 0;
    while (i + 1 < CAMERA.length && CAMERA[i + 1].t <= t) i++;
    const a = CAMERA[i];
    const b = CAMERA[Math.min(i + 1, CAMERA.length - 1)];
    const u = b === a || b.cut ? 0 : smooth(Math.min(1, Math.max(0, (t - a.t) / (b.t - a.t))));
    const position = a.position.clone().lerp(b.cut ? a.position : b.position, u);
    const target = a.target.clone().lerp(b.cut ? a.target : b.target, u);
    position.x += Math.sin(t * 0.37) * 0.012;
    position.y += Math.sin(t * 0.53 + 1) * 0.008;
    scene.setCamera(position, target, a.fov + ((b.cut ? a.fov : b.fov) - a.fov) * u);

    const caption = CAPTIONS.find(([from, to]) => t >= from && t < to);
    hud.setCaption(caption ? caption[2] : '');

    if (t < 4.6) {
      hud.setCard({ heading: 'Interactive Sculpture Truss', lines: ['a structure you can feel, see and hear'] });
    } else if (t >= 46.5) {
      hud.setCard({
        heading: 'One firmware. Many boards.',
        lines: [
          'Arduino Uno · Nano · Mega · Uno R4 · ESP32 · Raspberry Pi Pico …',
          { text: 'What you just watched is that firmware, compiled to WebAssembly.', small: true },
          { text: 'github.com/evan-kristof/InteractiveSculpture', small: true },
        ],
      });
    } else {
      hud.setCard(null);
    }
    hud.setVisible({ panel: t > 5.0 && t < 46.5, legend: t > 6.4 && t < 46.5, tags: t > 6.4 && t < 46.0, title: t > 4.6 && t < 46.5 });

    if (t >= DEMO_LENGTH) this.active = false;
  }

  get finished() { return !this.active && this.time >= DEMO_LENGTH; }
}
