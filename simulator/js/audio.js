/**
 * audio.js - plays the sounds the firmware asks for, through the page's speakers.
 *
 * The samples in ../sounds are the same recordings that go on the SD card of a DFPlayer Mini
 * (extras/sounds). Unlike that module the browser can layer them, so every creak is heard.
 *
 * SPDX-License-Identifier: MIT
 */
import { SOUND_NAMES } from './firmware.js';

const VARIANTS = { creak: 6 };  // creak1.mp3 .. creak6.mp3; everything else has one file
const FOLEY = ['clank', 'thud'];
const GAIN = { creak: 0.55, touch: 0.5, warning: 0.5, snap: 1.0, buckle: 1.0, collapse: 1.0, heal: 0.7, boot: 0.6, tare: 0.5, fault: 0.6, alarm: 0.7, clank: 0.7, thud: 0.9 };

export class AudioPlayer {
  constructor(base = new URL('../sounds/', import.meta.url)) {
    this.base = base;
    this.enabled = true;
    this.context = null;
    this.buffers = new Map();
    this.counter = 0;
    this.recentCreaks = [];  // when the last few creaks started (audio clock)
  }

  /** Browsers only allow sound after a click or key press; call this from one. */
  async unlock() {
    if (this.context) {
      if (this.context.state === 'suspended') await this.context.resume();
      return;
    }
    const Context = window.AudioContext || window.webkitAudioContext;
    if (!Context) return;
    this.context = new Context();
    this.master = this.context.createDynamicsCompressor();
    this.master.connect(this.context.destination);
    const names = [];
    for (const name of [...SOUND_NAMES.slice(1), ...FOLEY]) {
      const count = VARIANTS[name] ?? 1;
      for (let i = 1; i <= count; i++) names.push(count > 1 ? `${name}${i}` : name);
    }
    await Promise.all(names.map(async (name) => {
      try {
        const response = await fetch(new URL(`${name}.mp3`, this.base));
        if (!response.ok) return;
        this.buffers.set(name, await this.context.decodeAudioData(await response.arrayBuffer()));
      } catch {
        // A missing sample is not worth stopping the show for.
      }
    }));
  }

  /** heard: [{ kind: 'firmware' | 'foley', id, intensity 0..1, place 0..1 }] */
  play(heard) {
    if (!this.enabled || !this.context || this.context.state !== 'running') return;
    for (const item of heard) {
      const name = item.kind === 'firmware' ? SOUND_NAMES[item.id] : item.id;
      const count = VARIANTS[name] ?? 1;
      const buffer = this.buffers.get(count > 1 ? `${name}${1 + (this.counter++ % count)}` : name);
      if (!buffer) continue;
      const source = this.context.createBufferSource();
      source.buffer = buffer;
      // Creaks and impacts vary a little in pitch so repeats do not sound mechanical.
      if (name === 'creak' || item.kind === 'foley') source.playbackRate.value = 0.88 + ((this.counter * 37) % 25) / 100;
      const gain = this.context.createGain();
      gain.gain.value = (GAIN[name] ?? 0.6) * (0.35 + 0.65 * (item.intensity ?? 1));
      if (name === 'creak') {
        // A burst of creaks is one groan, not a dozen at full level on top of each other.
        const now = this.context.currentTime;
        this.recentCreaks = this.recentCreaks.filter((t) => now - t < 0.5);
        gain.gain.value /= Math.sqrt(1 + this.recentCreaks.length);
        this.recentCreaks.push(now);
      }
      const pan = this.context.createStereoPanner ? this.context.createStereoPanner() : null;
      if (pan) pan.pan.value = ((item.place ?? 0.5) - 0.5) * 1.4;
      source.connect(gain);
      if (pan) gain.connect(pan).connect(this.master); else gain.connect(this.master);
      source.start();
    }
  }
}
