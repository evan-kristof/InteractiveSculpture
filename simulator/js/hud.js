/**
 * hud.js - the text on top of the picture: title, captions, legend, member tags, a status
 * panel and a copy of the sculpture's own 16x2 LCD.
 *
 * Plain DOM, positioned over the canvas. Everything it shows is read from the firmware.
 *
 * SPDX-License-Identifier: MIT
 */
import { EventType, Failure, Phase, State } from './firmware.js';

const STATE_TEXT = {
  [State.REST]: ['RESTING', 'rest'],
  [State.ACTIVE]: ['UNDER LOAD', 'active'],
  [State.COLLAPSED]: ['COLLAPSED', 'collapsed'],
  [State.HEALING]: ['HEALING', 'healing'],
  [State.FAULT]: ['SENSOR FAULT', 'fault'],
};

function element(tag, className, parent, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text !== undefined) node.textContent = text;
  if (parent) parent.appendChild(node);
  return node;
}

/**
 * Fades elements in and out on the simulation clock. (CSS transitions run on the wall clock,
 * which is the wrong clock when frames are rendered one by one for a video.)
 */
class Fader {
  constructor() { this.items = new Map(); }
  /** Fade `node` in or out over `seconds`; 0 switches it at once. */
  set(node, visible, seconds = 0.5) {
    let item = this.items.get(node);
    if (!item) {
      item = { value: visible ? 1 : 0, target: 0, rate: 1 };
      this.items.set(node, item);
      node.style.opacity = item.value;
    }
    item.target = visible ? 1 : 0;
    item.rate = 1 / Math.max(0.001, seconds);
    if (seconds <= 0) {
      item.value = item.target;
      node.style.opacity = item.value;
    }
  }
  update(dt) {
    for (const [node, item] of this.items) {
      if (item.value === item.target) continue;
      const step = item.rate * dt;
      item.value = item.target > item.value ? Math.min(item.target, item.value + step) : Math.max(item.target, item.value - step);
      node.style.opacity = item.value.toFixed(3);
    }
  }
}

export class Hud {
  constructor(root, { unit = 'lb' } = {}) {
    this.root = root;
    this.unit = unit;
    this.fader = new Fader();
    this.tagCount = 6;          // how many member tags to show (the busiest ones)
    this.showTags = true;
    this.toasts = [];

    this.title = element('div', 'hud-title', root);
    element('div', 'hud-title-main', this.title, 'INTERACTIVE SCULPTURE TRUSS');
    this.titleSub = element('div', 'hud-title-sub', this.title, 'simulator: the firmware itself, compiled to WebAssembly');

    this.panel = element('div', 'hud-panel', root);
    this.stateBadge = element('div', 'hud-state', this.panel);
    const gaugeRow = element('div', 'hud-row', this.panel);
    element('span', 'hud-key', gaugeRow, 'busiest member');
    this.peakText = element('span', 'hud-value', gaugeRow);
    this.gauge = element('div', 'hud-gauge', this.panel);
    this.gaugeFill = element('div', 'hud-gauge-fill', this.gauge);
    element('div', 'hud-gauge-mark warn', this.gauge).style.left = '63.6%';      // 0.70 of 1.1
    element('div', 'hud-gauge-mark limit', this.gauge).style.left = '90.9%';     // 1.00 of 1.1
    const loadRow = element('div', 'hud-row', this.panel);
    element('span', 'hud-key', loadRow, 'applied load');
    this.loadText = element('span', 'hud-value', loadRow);
    const ledRow = element('div', 'hud-row', this.panel);
    element('span', 'hud-key', ledRow, 'LED current');
    this.ledText = element('span', 'hud-value', ledRow);
    this.lcd = element('div', 'hud-lcd', this.panel);
    this.lcdLines = [element('div', 'hud-lcd-line', this.lcd), element('div', 'hud-lcd-line', this.lcd)];
    element('div', 'hud-lcd-note', this.panel, 'the sculpture\'s 16 x 2 LCD');

    this.legend = element('div', 'hud-legend', root);
    const scale = element('div', 'hud-legend-scale', this.legend);
    element('span', 'hud-legend-end', scale, 'COMPRESSION');
    element('div', 'hud-legend-bar', scale);
    element('span', 'hud-legend-end', scale, 'TENSION');
    this.legendNote = element('div', 'hud-legend-note', this.legend);

    this.caption = element('div', 'hud-caption', root);
    this.captionText = element('div', 'hud-caption-text', this.caption);
    this.card = element('div', 'hud-card', root);
    this.tags = element('div', 'hud-tags', root);
    this.tagPool = [];
    this.loadTags = [];
    for (const node of [this.title, this.panel, this.legend, this.tags]) this.fader.set(node, true);
    this.fader.set(this.caption, false);
    this.fader.set(this.card, false);
    this.setCaption('');
    this.setCard(null);
  }

  /** Narration at the bottom of the frame. Empty string hides it. */
  setCaption(text) {
    if (text === this.captionValue) return;
    this.captionValue = text;
    if (text) this.captionText.textContent = text;
    this.fader.set(this.caption, Boolean(text), 0.45);
  }

  /** Full-frame title or end card: { heading, lines: [...] } or null. */
  setCard(card) {
    const key = card ? JSON.stringify(card) : '';
    if (key === this.cardKey) return;
    this.cardKey = key;
    this.fader.set(this.card, Boolean(card), 0.9);
    if (!card) return;
    this.card.replaceChildren();
    element('div', 'hud-card-heading', this.card, card.heading);
    for (const line of card.lines ?? []) element('div', line.small ? 'hud-card-small' : 'hud-card-line', this.card, line.text ?? line);
  }

  /** Show or hide parts of the overlay: { title, panel, legend, tags }. */
  setVisible(parts, seconds = 0.6) {
    for (const [name, node] of [['title', this.title], ['panel', this.panel], ['legend', this.legend], ['tags', this.tags]]) {
      if (name in parts) this.fader.set(node, parts[name], seconds);
    }
  }

  /** A short label that floats up from a point (used for snaps). */
  toast(text, kind, x, y) {
    const node = element('div', `hud-toast ${kind}`, this.root, text);
    node.style.left = `${x}px`;
    node.style.top = `${y}px`;
    this.toasts.push({ node, age: 0 });
  }

  update(firmware, twin, scene, dt, size) {
    const { width, height } = size;
    this.fader.update(dt);
    // ---- status panel ----
    const [label, className] = STATE_TEXT[firmware.state] ?? ['', ''];
    const damaged = firmware.brokenCount > 0 && firmware.state === State.ACTIVE;
    this.stateBadge.textContent = damaged ? `${firmware.brokenCount} MEMBER${firmware.brokenCount > 1 ? 'S' : ''} FAILED` : label;
    this.stateBadge.className = `hud-state ${damaged ? 'damaged' : className}`;

    let busiest = -1;
    let peak = 0;
    const states = firmware.members.map((_, m) => firmware.member(m));
    states.forEach((s, m) => {
      if (s.phase !== Phase.SNAPPED && s.utilization > peak) {
        peak = s.utilization;
        busiest = m;
      }
    });
    if (busiest >= 0 && peak > 0.02) {
      const s = states[busiest];
      this.peakText.textContent = `M${busiest + 1}  ${s.force >= 0 ? 'T' : 'C'}  ${Math.round(peak * 100)}%`;
    } else {
      this.peakText.textContent = 'none';
    }
    this.gaugeFill.style.width = `${Math.min(100, peak / 1.1 * 100)}%`;
    this.gaugeFill.className = `hud-gauge-fill ${peak >= 0.9 ? 'critical' : peak >= 0.7 ? 'warn' : ''}`;

    let total = 0;
    for (let k = 0; k < firmware.loads.length; k++) total += Math.abs(firmware.loadEstimate(k));
    this.loadText.textContent = `${total.toFixed(1)} ${this.unit}`;
    this.ledText.textContent = `${(firmware.ledMilliamps / 1000).toFixed(2)} A`;
    const lcd = firmware.lcd();
    this.lcdLines[0].textContent = lcd[0];
    this.lcdLines[1].textContent = lcd[1];
    this.legendNote.textContent = twin.exaggeration > 0
      ? 'brightness = share of the member\'s capacity in use   ·   deflection exaggerated for visibility'
      : 'brightness = share of the member\'s capacity in use';

    // ---- member tags: the busiest few ----
    const ranked = states
      .map((s, m) => ({ s, m }))
      .filter(({ s }) => this.showTags && s.phase !== Phase.SNAPPED && s.utilization > 0.1)
      .sort((p, q) => q.s.utilization - p.s.utilization)
      .slice(0, this.tagCount);
    while (this.tagPool.length < ranked.length) this.tagPool.push(element('div', 'hud-tag', this.tags));
    this.tagPool.forEach((node, i) => {
      if (i >= ranked.length) {
        node.style.opacity = 0;
        return;
      }
      const { s, m } = ranked[i];
      const point = scene.project(scene.memberPoint(firmware, twin, m, 0.5), width, height);
      const tension = s.force >= 0;
      node.textContent = `${tension ? 'T' : 'C'} ${Math.abs(s.force).toFixed(1)}`;
      node.className = `hud-tag ${tension ? 'tension' : 'compression'} ${s.phase >= Phase.WARNING ? 'warn' : ''}`;
      node.style.opacity = point.visible ? 1 : 0;
      node.style.transform = `translate(${point.x.toFixed(1)}px, ${(point.y - 20).toFixed(1)}px) translate(-50%, -100%)`;
    });

    // ---- weights ----
    // The caption owns the bottom of the frame: a weight tag that would sit on it is left out.
    const captionShown = (this.fader.items.get(this.caption)?.value ?? 0) > 0.02;
    const captionTop = captionShown ? this.captionText.getBoundingClientRect().top : Infinity;
    const hung = twin.weights.filter((w) => w.state === 'hung' && twin.mode !== 'collapsed');
    while (this.loadTags.length < hung.length) this.loadTags.push(element('div', 'hud-load', this.tags));
    this.loadTags.forEach((node, i) => {
      if (i >= hung.length || !this.showTags) {
        node.style.opacity = 0;
        return;
      }
      const w = hung[i];
      const stack = hung.filter((other, j) => other.load === w.load && j < i).length;
      const p = scene.project(scene.worldPoint(w.particle.x, w.particle.y - 0.075), width, height);
      const y = p.y + 6 + stack * 18;
      node.textContent = `${w.pounds} ${this.unit}`;
      node.style.opacity = y + height * 0.03 > captionTop ? 0 : 1;
      node.style.transform = `translate(${p.x.toFixed(1)}px, ${y.toFixed(1)}px) translate(-50%, 0)`;
    });

    // ---- toasts ----
    for (const toast of this.toasts) {
      toast.age += dt;
      toast.node.style.opacity = Math.max(0, Math.min(1, toast.age / 0.12, (2.6 - toast.age) / 0.6));
      toast.node.style.transform = `translate(-50%, ${(-28 - toast.age * 16).toFixed(1)}px)`;
      if (toast.age >= 2.6) toast.node.remove();
    }
    this.toasts = this.toasts.filter((toast) => toast.age < 2.6);
  }

  /** Announce events worth a label. */
  handle(events, firmware, twin, scene, size) {
    for (const event of events) {
      if (event.type === EventType.SNAP) {
        const state = firmware.member(event.index);
        const point = scene.project(scene.memberPoint(firmware, twin, event.index, state.breakAt), size.width, size.height);
        const text = event.value === Failure.BUCKLE ? `M${event.index + 1} BUCKLED` : `M${event.index + 1} SNAPPED`;
        this.toast(text, event.value === Failure.BUCKLE ? 'buckle' : 'rupture', point.x, point.y);
      } else if (event.type === EventType.COLLAPSE) {
        this.toast('COLLAPSE', 'collapse', size.width / 2, size.height * 0.34);
      }
    }
  }
}
