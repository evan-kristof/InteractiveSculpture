/**
 * firmware.js - the InteractiveTruss firmware, running in this page.
 *
 * wasm/itruss_sim.wasm is the library from src/, compiled to WebAssembly (see
 * wasm/sim_api.cpp and wasm/build.sh). Nothing here re-implements the firmware; this class
 * only makes the exported C functions pleasant to call from JavaScript.
 *
 * SPDX-License-Identifier: MIT
 */

export const Phase = Object.freeze({ OK: 0, WARNING: 1, CRITICAL: 2, SNAPPED: 3, HEALING: 4 });
export const State = Object.freeze({ REST: 0, ACTIVE: 1, COLLAPSED: 2, HEALING: 3, FAULT: 4 });
export const Failure = Object.freeze({ RUPTURE: 0, BUCKLE: 1 });

export const EventType = Object.freeze({
  BOOT: 0, TOUCH: 1, REST: 2, WARNING: 3, SNAP: 4, COLLAPSE: 5, HEAL_START: 6, HEALED: 7,
  FAULT: 8, FAULT_CLEARED: 9, SENSOR_LOST: 10, SENSOR_BACK: 11, ALARM: 12, ALARM_CLEARED: 13,
  TARE: 14, CALIBRATED: 15,
});

export const Sound = Object.freeze({
  NONE: 0, BOOT: 1, TOUCH: 2, CREAK: 3, WARNING: 4, SNAP: 5, BUCKLE: 6, COLLAPSE: 7, HEAL: 8,
  FAULT: 9, ALARM: 10, TARE: 11,
});

export const SOUND_NAMES = ['none', 'boot', 'touch', 'creak', 'warning', 'snap', 'buckle',
  'collapse', 'heal', 'fault', 'alarm', 'tare'];

export const PRESETS = [
  { id: 3, name: 'Pratt bridge, cross-braced', note: '23 members, 5 hanger cells' },
  { id: 0, name: 'Classic triangle', note: '3 members, a cell in each' },
  { id: 1, name: 'Two-cell triangle', note: 'third member is inferred' },
  { id: 2, name: 'Warren truss', note: '19 members, 4 hanger cells' },
  { id: 4, name: 'Howe bridge, cross-braced', note: '23 members, 5 hanger cells' },
];

export class Firmware {
  /** Fetch and instantiate the module. */
  static async load(url = new URL('../wasm/itruss_sim.wasm', import.meta.url)) {
    const response = await fetch(url);
    if (!response.ok) throw new Error(`could not load ${url}: ${response.status}`);
    const { instance } = await WebAssembly.instantiate(await response.arrayBuffer(), {});
    if (instance.exports._initialize) instance.exports._initialize();
    return new Firmware(instance.exports);
  }

  constructor(exports) {
    this.x = exports;
    this.joints = [];
    this.members = [];
    this.loads = [];
    this.sensors = [];
    this.pixelCount = 0;
  }

  /**
   * Describe one of the built-in sculptures and start it.
   * @returns {number} the firmware's ConfigError (0 = ok)
   */
  init(preset, { ledsPerMetre = 60, seed = 1, bootSweep = true } = {}) {
    const x = this.x;
    x.sim_set_boot_sweep(bootSweep ? 1 : 0);  // before init: the sweep starts when it boots
    const error = x.sim_init(preset, ledsPerMetre, seed);
    this.preset = preset;

    this.joints = [];
    for (let j = 0; j < x.sim_joint_count(); j++) {
      this.joints.push({ x: x.sim_joint_x(j), y: x.sim_joint_y(j), fixity: x.sim_joint_fixity(j) });
    }
    this.members = [];
    for (let m = 0; m < x.sim_member_count(); m++) {
      const a = x.sim_member_a(m);
      const b = x.sim_member_b(m);
      this.members.push({
        a, b,
        length: Math.hypot(this.joints[b].x - this.joints[a].x, this.joints[b].y - this.joints[a].y),
        firstPixel: x.sim_member_first_pixel(m),
        pixels: x.sim_member_pixels(m),
      });
    }
    this.loads = [];
    for (let k = 0; k < x.sim_load_count(); k++) {
      this.loads.push({ joint: x.sim_load_joint(k), dx: x.sim_load_dx(k), dy: x.sim_load_dy(k) });
    }
    this.sensors = [];
    for (let i = 0; i < x.sim_sensor_count(); i++) {
      this.sensors.push({ kind: x.sim_sensor_kind(i) === 1 ? 'load' : 'member', index: x.sim_sensor_index(i) });
    }
    this.pixelCount = x.sim_pixel_count();
    this.displacements = new Float32Array(this.joints.length * 2);
    return error;
  }

  // ---- inputs ---------------------------------------------------------------------------

  /** Force really acting at a load point (the simulated load cells pick it up from there). */
  setLoad(k, value) { this.x.sim_set_load(k, value); }
  setCapacity(m, tension, compression) { this.x.sim_set_capacity(m, tension, compression); }
  setPalette(id) { this.x.sim_set_palette(id); }
  setBrightness(value) { this.x.sim_set_brightness(value); }
  setLedBudget(milliamps) { this.x.sim_set_led_budget(milliamps); }
  setSnapEnabled(on) { this.x.sim_set_snap(on ? 1 : 0); }
  setSampleRate(perSecond) { this.x.sim_set_sample_rate(perSecond); }
  setSensorNoise(counts) { this.x.sim_set_sensor_noise(counts); }
  unplugSensor(i, unplugged) { this.x.sim_unplug_sensor(i, unplugged ? 1 : 0); }
  heal() { this.x.sim_heal(); }
  breakMember(m, failure = Failure.RUPTURE) { return this.x.sim_break(m, failure) === 1; }

  /** Run the firmware's loop() for this many simulated milliseconds. */
  step(milliseconds) { this.x.sim_step(Math.max(0, Math.round(milliseconds))); }

  // ---- outputs --------------------------------------------------------------------------

  get time() { return this.x.sim_time(); }
  get state() { return this.x.sim_state(); }
  get alarm() { return this.x.sim_alarm() === 1; }
  get brokenCount() { return this.x.sim_broken_count(); }
  get peakUtilization() { return this.x.sim_peak_utilization(); }
  get ledMilliamps() { return this.x.sim_led_milliamps(); }
  get frames() { return this.x.sim_frames(); }

  /** RGB bytes of the LED strip (3 per pixel), exactly as they would be clocked out. */
  get pixels() {
    return new Uint8Array(this.x.memory.buffer, this.x.sim_pixels(), this.pixelCount * 3);
  }

  member(m) {
    const x = this.x;
    return {
      force: x.sim_member_force(m),
      utilization: x.sim_member_utilization(m),
      phase: x.sim_member_phase(m),
      failure: x.sim_member_failure(m),
      breakAt: x.sim_member_break_at(m) / 255,
      phaseSince: x.sim_member_phase_since(m),
    };
  }
  memberCapacity(m, tension) { return this.x.sim_member_capacity(m, tension ? 1 : 0); }
  influence(m, k) { return this.x.sim_influence(m, k); }
  loadEstimate(k) { return this.x.sim_load_estimate(k); }
  sensorForce(i) { return this.x.sim_sensor_force(i); }

  /** Joint displacements of the (possibly damaged) virtual structure: x0, y0, x1, y1, ... */
  readDisplacements() {
    for (let i = 0; i < this.displacements.length; i++) this.displacements[i] = this.x.sim_displacement(i);
    return this.displacements;
  }

  /** Events since the last call. */
  takeEvents() {
    const x = this.x;
    const out = [];
    for (let i = 0; i < x.sim_event_count(); i++) {
      out.push({ time: x.sim_event_time(i), type: x.sim_event_type(i), index: x.sim_event_index(i), value: x.sim_event_value(i) });
    }
    x.sim_events_clear();
    return out;
  }

  /** Sounds the firmware asked for since the last call. */
  takeSounds() {
    const x = this.x;
    const out = [];
    for (let i = 0; i < x.sim_sound_count(); i++) {
      out.push({ time: x.sim_sound_time(i), sound: x.sim_sound_id(i), intensity: x.sim_sound_intensity(i) / 255, place: x.sim_sound_place(i) / 255 });
    }
    x.sim_sounds_clear();
    return out;
  }

  /** The two lines of the 16x2 LCD. */
  lcd() {
    const lines = [];
    for (let row = 0; row < 2; row++) {
      let text = '';
      for (let column = 0; column < 16; column++) text += String.fromCharCode(this.x.sim_lcd_char(row, column));
      lines.push(text);
    }
    return lines;
  }
}
