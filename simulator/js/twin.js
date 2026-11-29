/**
 * twin.js - what the virtual structure would look like if its failures were real.
 *
 * The firmware decides everything that matters: member forces, which member snaps, whether
 * what is left can still stand. This module only gives those decisions a body:
 *
 *   - while the structure stands, the joints move by the displacements the firmware's own
 *     solver reports, exaggerated so they are visible, with a little springiness
 *   - a ruptured member becomes two halves that swing from their joints; a buckled member
 *     folds at its kink
 *   - once the firmware reports a collapse, the bars that are left fall as rigid links
 *     under gravity (position-based dynamics), weights and all
 *   - on heal, everything runs back to where it belongs
 *
 * Planar, in the truss's own coordinates (x right, y up, metres).
 *
 * SPDX-License-Identifier: MIT
 */
import { EventType, Failure, Phase, State } from './firmware.js';

const GRAVITY = -5.5;           // m/s^2: gentler than the real thing so the eye can follow
const SUBSTEP = 1 / 240;
const ITERATIONS = 14;
const JOINT_HZ = 3.2;           // how lively the joints follow the solver
const JOINT_DAMPING = 0.42;
const ROPE = 0.21;              // joint to the centre of a hanging weight
const ROLLER_TRAVEL = 0.06;     // how far a roller can slide before it leaves its seat
const KINK_SLACK = 1.035;       // a buckled member is drawn a touch long so its kink always shows

class Particle {
  constructor(x, y, invMass) {
    this.x = x; this.y = y; this.px = x; this.py = y;
    this.invMass = invMass;     // 0 = moved from outside (kinematic)
    this.radius = 0.012;
    this.fixY = null;           // roller: stays at this height ...
    this.seatX = x;             // ... while it is within reach of this position
  }
  place(x, y) { this.x = this.px = x; this.y = this.py = y; }
}

export class Twin {
  /**
   * @param firmware   an initialised Firmware
   * @param options    { floorY, exaggeration }  floorY: top of the plinth, relative to the
   *                   bottom chord (negative)
   */
  constructor(firmware, options = {}) {
    this.fw = firmware;
    this.floorY = options.floorY ?? -0.45;
    this.fullScaleDeflection = options.fullScaleDeflection ?? 0.035;
    this.reset();
  }

  reset() {
    const fw = this.fw;
    this.mode = 'standing';     // 'standing' | 'collapsed' | 'healing'
    this.time = 0;
    this.rest = fw.joints.map((j) => ({ x: j.x, y: j.y }));
    this.joints = fw.joints.map((j) => new Particle(j.x, j.y, 0));
    this.velocity = fw.joints.map(() => ({ x: 0, y: 0 }));
    this.members = fw.members.map((m, index) => ({
      index, a: m.a, b: m.b, length: m.length,
      broken: false, failure: Failure.RUPTURE, split: 0.5,
      tipA: null, tipB: null, kink: null,   // particles, created when it breaks
      brokenAt: 0,
    }));
    this.links = [];            // rigid links between particles (only while collapsed)
    this.loose = [];            // particles that always obey gravity: tips, kinks, weights
    this.weights = [];
    this.manual = new Array(fw.loads.length).fill(0);
    this.healFrom = null;
    this.healT = 0;
    this.healDuration = 1.5;
    this.shake = 0;             // camera shake energy, 0..1, decays
    this.accumulator = 0;
    this.impacts = [];          // things that just made a noise: weights landing, bars hitting the floor
    this.minX = Math.min(...fw.joints.map((j) => j.x));
    this.spanX = Math.max(...fw.joints.map((j) => j.x)) - this.minX || 1;
    this.exaggeration = this.#pickExaggeration();
  }

  /**
   * Scale between solver displacements and metres on screen: the load that brings the first
   * member to its limit, applied at mid-span, shows as `fullScaleDeflection`.
   */
  #pickExaggeration() {
    const fw = this.fw;
    if (fw.loads.length === 0) return 0;
    // Displacement per unit load is not exported directly; measure it from the influence
    // matrix instead: strain energy U = 1/2 sum(N^2 L / EA) = 1/2 P d  ->  d = sum(N^2 L).
    let worst = 0;
    let limit = Infinity;
    const k = Math.floor(fw.loads.length / 2);
    for (let m = 0; m < fw.members.length; m++) {
      const n = fw.influence(m, k);
      worst += n * n * fw.members[m].length;
      if (Math.abs(n) > 1e-4) {
        limit = Math.min(limit, fw.memberCapacity(m, n > 0) / Math.abs(n));
      }
    }
    if (!isFinite(limit) || limit > 1e6) limit = 20;
    /** The mid-span load that takes the first member to its limit. */
    this.fullScaleLoad = limit;
    return worst > 0 ? this.fullScaleDeflection / (worst * limit) : 0;
  }

  // ---- loads ------------------------------------------------------------------------------

  /** Hang a weight on a load point. It swings in from the side and settles on the hook. */
  hang(loadIndex, pounds, { from = 1 } = {}) {
    const joint = this.joints[this.fw.loads[loadIndex].joint];
    const p = new Particle(joint.x + 0.5 * from, joint.y - ROPE + 0.28, 1 / (0.4 + pounds * 0.25));
    p.radius = 0.02 + 0.0045 * Math.cbrt(pounds) * 3;
    const weight = {
      load: loadIndex, pounds, particle: p, state: 'incoming', t: 0,
      startX: p.x, startY: p.y, hungAt: 0, opacity: 0,
    };
    this.weights.push(weight);
    return weight;
  }

  /** Take the weights off a load point (all of them if no weight is given). */
  unhang(loadIndex, weight = null) {
    for (const w of this.weights) {
      if (w.load !== loadIndex || (weight && w !== weight)) continue;
      if (w.state === 'hung' || w.state === 'incoming') {
        w.state = 'leaving';
        w.t = 0;
        w.startX = w.particle.x;
        w.startY = w.particle.y;
        const index = this.loose.indexOf(w.particle);
        if (index >= 0) this.loose.splice(index, 1);
      }
    }
  }

  /** What made a noise since the last call: [{ type: 'clank' | 'thud', strength 0..1, place 0..1 }]. */
  takeImpacts() {
    const out = this.impacts;
    this.impacts = [];
    return out;
  }

  #place(x) { return Math.min(1, Math.max(0, (x - this.minX) / this.spanX)); }

  /** A hand pushing (positive) or pulling on a load point, in force units. */
  setManualLoad(loadIndex, force) { this.manual[loadIndex] = force; }

  /** The force the firmware's load cell at this point should see right now. */
  appliedLoad(loadIndex) {
    let total = this.manual[loadIndex] || 0;
    for (const w of this.weights) {
      if (w.load !== loadIndex || w.state !== 'hung') continue;
      const age = this.time - w.hungAt;
      // The weight drops the last centimetre onto the hook: a short, decaying bounce.
      total += w.pounds * (1 + 0.18 * Math.exp(-age / 0.16) * Math.cos(2 * Math.PI * 3.6 * age));
    }
    return total;
  }

  // ---- stepping ---------------------------------------------------------------------------

  /** Feed the firmware's events of this frame. */
  handle(events) {
    for (const event of events) {
      if (event.type === EventType.SNAP) this.#snap(event.index, event.value);
      if (event.type === EventType.COLLAPSE) this.#collapse();
      if (event.type === EventType.HEAL_START) this.#startHeal();
    }
  }

  /** Advance by dt seconds. Call after the firmware has been stepped. */
  update(dt) {
    this.time += dt;
    this.shake *= Math.exp(-dt * 5);
    this.#animateWeights(dt);

    if (this.mode === 'healing') {
      this.#heal(dt);
      return;
    }
    if (this.mode === 'standing') this.#follow(dt);

    // Fixed substeps: the motion is the same at any frame rate, and repeatable.
    this.accumulator += dt;
    while (this.accumulator >= SUBSTEP - 1e-9) {
      this.#physics(SUBSTEP);
      this.accumulator -= SUBSTEP;
    }
  }

  /** Joints track the solver's (exaggerated) displacements like a slightly bouncy structure. */
  #follow(dt) {
    const d = this.fw.readDisplacements();
    const w = 2 * Math.PI * JOINT_HZ;
    const steps = Math.max(1, Math.ceil(dt / 0.004));
    const h = dt / steps;
    for (let j = 0; j < this.joints.length; j++) {
      const p = this.joints[j];
      const v = this.velocity[j];
      const tx = this.rest[j].x + d[2 * j] * this.exaggeration;
      const ty = this.rest[j].y + d[2 * j + 1] * this.exaggeration;
      for (let s = 0; s < steps; s++) {
        v.x += (w * w * (tx - p.x) - 2 * JOINT_DAMPING * w * v.x) * h;
        v.y += (w * w * (ty - p.y) - 2 * JOINT_DAMPING * w * v.y) * h;
        p.px = p.x; p.py = p.y;
        p.x += v.x * h;
        p.y += v.y * h;
      }
    }
  }

  #snap(memberIndex, failure) {
    const m = this.members[memberIndex];
    if (m.broken) return;
    const state = this.fw.member(memberIndex);
    m.broken = true;
    m.failure = failure;
    m.split = Math.min(0.8, Math.max(0.2, state.breakAt));
    m.brokenAt = this.time;
    this.shake = Math.min(1, this.shake + 0.55);

    const a = this.joints[m.a];
    const b = this.joints[m.b];
    const bx = a.x + (b.x - a.x) * m.split;
    const by = a.y + (b.y - a.y) * m.split;
    const length = Math.hypot(b.x - a.x, b.y - a.y) || 1;
    const nx = -(b.y - a.y) / length;
    const ny = (b.x - a.x) / length;
    // Deterministic "random" side for the recoil, different for each member and each time.
    const side = ((memberIndex * 7 + Math.floor(this.time * 13)) % 2) ? 1 : -1;

    if (failure === Failure.BUCKLE) {
      // One extra particle at the kink, tied to both joints: the member folds.
      const kink = new Particle(bx + nx * 0.004 * side, by + ny * 0.004 * side, 1 / 0.15);
      kink.px = kink.x - nx * 0.0035 * side;  // a shove sideways
      kink.py = kink.y - ny * 0.0035 * side;
      m.kink = kink;
      m.linkA = { p: kink, q: a, rest: m.length * m.split * KINK_SLACK };
      m.linkB = { p: kink, q: b, rest: m.length * (1 - m.split) * KINK_SLACK };
      this.loose.push(kink);
    } else {
      // Two free ends that whip apart and then swing from their joints.
      const kick = 0.006 * side;
      const tipA = new Particle(bx, by, 1 / 0.1);
      const tipB = new Particle(bx, by, 1 / 0.1);
      tipA.px = bx - nx * kick + (b.x - a.x) / length * 0.002;
      tipA.py = by - ny * kick + (b.y - a.y) / length * 0.002;
      tipB.px = bx + nx * kick - (b.x - a.x) / length * 0.002;
      tipB.py = by + ny * kick - (b.y - a.y) / length * 0.002;
      m.tipA = tipA;
      m.tipB = tipB;
      m.linkA = { p: tipA, q: a, rest: m.length * m.split };
      m.linkB = { p: tipB, q: b, rest: m.length * (1 - m.split) };
      this.loose.push(tipA, tipB);
    }
  }

  #collapse() {
    if (this.mode === 'collapsed') return;
    this.mode = 'collapsed';
    this.shake = 1;
    this.links = [];
    for (let j = 0; j < this.joints.length; j++) {
      const p = this.joints[j];
      const fixity = this.fw.joints[j].fixity;
      const v = this.velocity[j];
      p.invMass = fixity === 3 ? 0 : 1 / 0.35;
      p.fixY = fixity === 2 ? p.y : null;
      p.seatX = this.rest[j].x;
      p.px = p.x - v.x * SUBSTEP;  // keep the velocity it had
      p.py = p.y - v.y * SUBSTEP;
    }
    for (const m of this.members) {
      if (m.broken) continue;
      const a = this.joints[m.a];
      const b = this.joints[m.b];
      this.links.push({ p: a, q: b, rest: Math.hypot(b.x - a.x, b.y - a.y) });
    }
  }

  #physics(h) {
    const dynamic = this.mode === 'collapsed' ? [...this.joints, ...this.loose] : this.loose;
    for (const p of dynamic) {
      if (p.invMass === 0) continue;
      const vx = (p.x - p.px) * 0.9985;
      const vy = (p.y - p.py) * 0.9985;
      p.px = p.x; p.py = p.y;
      p.x += vx;
      p.y += vy + GRAVITY * h * h;
    }

    for (let i = 0; i < ITERATIONS; i++) {
      if (this.mode === 'collapsed') {
        for (const link of this.links) solveLink(link, false);
      }
      for (const m of this.members) {
        if (!m.broken) continue;
        solveLink(m.linkA, false);
        solveLink(m.linkB, false);
      }
      for (const w of this.weights) {
        if (w.state === 'hung') solveLink(w.rope, true);
      }
      for (const p of dynamic) {
        if (p.fixY !== null) {
          // A roller bearing only carries the truss while it is still on its seat; pulled
          // too far sideways, that end drops off the pier.
          if (Math.abs(p.x - p.seatX) <= ROLLER_TRAVEL) p.y = p.fixY; else p.fixY = null;
        }
        const floor = this.floorY + p.radius;
        if (p.y < floor) {
          // The first hard contact of each fall is worth a sound.
          const speed = (p.py - p.y) / h;
          if (i === 0 && speed > 0.9 && this.time - (p.lastThud ?? -1) > 0.35 && this.impacts.length < 6) {
            p.lastThud = this.time;
            const mass = p.invMass > 0 ? 1 / p.invMass : 1;
            this.impacts.push({ type: 'thud', strength: Math.min(1, speed / 3.2 * Math.min(1.6, 0.5 + mass / 3)), place: this.#place(p.x) });
            this.shake = Math.min(1, this.shake + 0.12 * Math.min(2, mass));
          }
          p.y = floor;
          p.x -= (p.x - p.px) * 0.35;  // friction
          if (p.py < floor) p.py = floor + (floor - p.py) * 0.12;  // a dull bounce
        }
      }
    }
  }

  #animateWeights(dt) {
    for (const w of this.weights) {
      w.t += dt;
      const p = w.particle;
      const joint = this.joints[this.fw.loads[w.load].joint];
      if (w.state === 'incoming') {
        // Carried in along an arc and lowered until the hook takes it.
        const duration = 0.9;
        const u = Math.min(1, w.t / duration);
        const e = u * u * (3 - 2 * u);
        const targetX = joint.x;
        const targetY = joint.y - ROPE;
        p.place(w.startX + (targetX - w.startX) * e,
                w.startY + (targetY - w.startY) * e + Math.sin(e * Math.PI) * 0.05);
        w.opacity = Math.min(1, w.t / 0.25);
        if (u >= 1) {
          w.state = 'hung';
          w.hungAt = this.time;
          this.impacts.push({ type: 'clank', strength: Math.min(1, 0.35 + w.pounds / 24), place: this.#place(p.x) });
          w.rope = { p, q: joint, rest: ROPE };
          p.px = p.x - 0.0012;  // let go with a slight swing
          p.py = p.y + 0.0006;
          this.loose.push(p);
        }
      } else if (w.state === 'leaving') {
        const u = Math.min(1, w.t / 0.7);
        const e = u * u;
        p.place(w.startX + 0.45 * e, w.startY + 0.22 * e);
        w.opacity = 1 - u;
        if (u >= 1) w.state = 'gone';
      }
    }
    this.weights = this.weights.filter((w) => w.state !== 'gone');
  }

  #startHeal() {
    this.mode = 'healing';
    this.healT = 0;
    this.links = [];
    this.healFrom = {
      joints: this.joints.map((p) => ({ x: p.x, y: p.y })),
      members: this.members.map((m) => m.broken ? {
        tipA: m.tipA ? { x: m.tipA.x, y: m.tipA.y } : null,
        tipB: m.tipB ? { x: m.tipB.x, y: m.tipB.y } : null,
        kink: m.kink ? { x: m.kink.x, y: m.kink.y } : null,
      } : null),
    };
    // Whatever was dangling stops being simulated; it is animated home instead.
    this.loose = this.loose.filter((p) => this.weights.some((w) => w.particle === p));
  }

  /** Everything glides back into place, like the collapse played backwards. */
  #heal(dt) {
    this.healT += dt;
    const u = Math.min(1, this.healT / this.healDuration);
    const e = u < 0.5 ? 4 * u * u * u : 1 - Math.pow(-2 * u + 2, 3) / 2;
    const d = this.fw.readDisplacements();
    for (let j = 0; j < this.joints.length; j++) {
      const from = this.healFrom.joints[j];
      const tx = this.rest[j].x + d[2 * j] * this.exaggeration;
      const ty = this.rest[j].y + d[2 * j + 1] * this.exaggeration;
      this.joints[j].place(from.x + (tx - from.x) * e, from.y + (ty - from.y) * e);
      this.velocity[j].x = this.velocity[j].y = 0;
    }
    for (const m of this.members) {
      if (!m.broken) continue;
      const from = this.healFrom.members[m.index];
      const a = this.joints[m.a];
      const b = this.joints[m.b];
      const hx = a.x + (b.x - a.x) * m.split;
      const hy = a.y + (b.y - a.y) * m.split;
      for (const key of ['tipA', 'tipB', 'kink']) {
        if (m[key]) m[key].place(from[key].x + (hx - from[key].x) * e, from[key].y + (hy - from[key].y) * e);
      }
    }
    // Weights that are still on their hooks ride along.
    for (const w of this.weights) {
      if (w.state === 'hung') {
        const joint = this.joints[this.fw.loads[w.load].joint];
        w.particle.place(joint.x, joint.y - ROPE);
      }
    }
    if (u >= 1) {
      for (const m of this.members) {
        m.broken = false;
        m.tipA = m.tipB = m.kink = null;
      }
      for (const p of this.joints) {
        p.invMass = 0;
        p.fixY = null;
      }
      this.mode = 'standing';
      this.healFrom = null;
    }
  }

  // ---- what to draw -----------------------------------------------------------------------

  /**
   * End points of the two halves of a member: half A runs from joint a to `endA`, half B
   * from joint b to `endB`. For an intact member both ends meet on the line between the joints.
   */
  halves(memberIndex) {
    const m = this.members[memberIndex];
    const a = this.joints[m.a];
    const b = this.joints[m.b];
    if (!m.broken) {
      const x = a.x + (b.x - a.x) * m.split;
      const y = a.y + (b.y - a.y) * m.split;
      return { a, b, endA: { x, y }, endB: { x, y }, broken: false };
    }
    if (m.kink) return { a, b, endA: m.kink, endB: m.kink, broken: true, buckled: true };
    return { a, b, endA: m.tipA, endB: m.tipB, broken: true, buckled: false };
  }

  /** True while the picture differs from the firmware's "all members intact" state. */
  get damaged() { return this.members.some((m) => m.broken); }
}

/** Move two particles so that they are `rest` apart (or at most `rest` apart for a rope). */
function solveLink(link, ropeOnly) {
  const { p, q, rest } = link;
  const dx = q.x - p.x;
  const dy = q.y - p.y;
  const distance = Math.hypot(dx, dy);
  if (distance < 1e-9 || (ropeOnly && distance <= rest)) return;
  const total = p.invMass + q.invMass;
  if (total === 0) return;
  const correction = (distance - rest) / distance / total;
  p.x += dx * correction * p.invMass;
  p.y += dy * correction * p.invMass;
  q.x -= dx * correction * q.invMass;
  q.y -= dy * correction * q.invMass;
}

export { Phase, State };
