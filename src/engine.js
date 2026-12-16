// Gesture → MIDI engine. Pure logic: no DOM, camera or audio, so it runs under node:test.
//
// Coordinates: x is 0..1 left→right as the player sees the mirrored picture,
// h ("height") is 0..1 with 0 at the bottom of the frame and 1 at the top.
// A hand is "in the field" while it is below cfg.ceiling, like a hand inside
// the sensing range of the hardware.

import { regionNotes, padNote, regionLabel, noteName } from './theory.js';

export const DEFAULT_CC = {
  press: 36, // nearness to the bottom of the field
  pulse: 35, // how far the hand has risen since the strike
  sway: 37, // left-right position inside the current region
  x: 50, // full-surface X of the playing hand
  y: 38, // full-surface height of the playing hand
  sculptX: 16, // second hand X
  sculptY: 17, // second hand height
  knobBase: 20, // knobs 1-8 → CC 20-27
  buttonBase: 102, // buttons 1-8 → CC 102-109
  regionBase: 73, // mod regions: trigger CC 73, 75, … / follow CC 74, 76, …
};

export const DEFAULT_CONFIG = {
  channel: 1,
  key: 11, // B
  scale: 'minor',
  octave: 3,
  regions: 8,
  mode: 'notes', // 'notes' | 'chords' | 'mod'
  twoHand: 'sculpt', // 'sculpt' (second hand shapes) | 'play' (both hands play)
  ceiling: 0.8,
  buttonMode: 'toggle', // 'toggle' | 'momentary'
  padVelocity: 100,
  cc: DEFAULT_CC,
};

const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
const to7 = (v) => Math.round(clamp(v, 0, 1) * 127);

/** Strike velocity from hand speed (frame-widths per second). */
export function strikeVelocity(speed) {
  return Math.round(clamp(36 + ((speed - 0.15) / 2.35) * 91, 36, 127));
}

/**
 * Gives raw detections stable ids, smooths them and estimates velocity.
 * A hand that drops out for less than `graceMs` keeps its id (and its notes).
 */
export class HandTracks {
  constructor({ graceMs = 160, posTau = 40, velTau = 60, maxJump = 0.4 } = {}) {
    Object.assign(this, { graceMs, posTau, velTau, maxJump });
    this.tracks = [];
    this.nextId = 1;
  }

  update(points, t) {
    const pairs = [];
    this.tracks.forEach((tr, ti) =>
      points.forEach((p, pi) => pairs.push([Math.hypot(p.x - tr.rawX, p.h - tr.rawH), ti, pi])),
    );
    pairs.sort((a, b) => a[0] - b[0]);
    const usedT = new Set();
    const usedP = new Set();
    for (const [d, ti, pi] of pairs) {
      if (d > this.maxJump || usedT.has(ti) || usedP.has(pi)) continue;
      usedT.add(ti);
      usedP.add(pi);
      const tr = this.tracks[ti];
      const p = points[pi];
      const dt = t - tr.seen;
      if (dt > 0) {
        const a = 1 - Math.exp(-dt / this.posTau);
        const b = 1 - Math.exp(-dt / this.velTau);
        tr.vx += b * (((p.x - tr.rawX) / dt) * 1000 - tr.vx);
        tr.vh += b * (((p.h - tr.rawH) / dt) * 1000 - tr.vh);
        tr.x += a * (p.x - tr.x);
        tr.h += a * (p.h - tr.h);
        tr.frames++;
      }
      tr.rawX = p.x;
      tr.rawH = p.h;
      tr.seen = t;
      tr.extra = p.extra;
    }
    this.tracks = this.tracks.filter((tr, ti) => usedT.has(ti) || t - tr.seen <= this.graceMs);
    points.forEach((p, pi) => {
      if (usedP.has(pi)) return;
      this.tracks.push({
        id: this.nextId++, x: p.x, h: p.h, rawX: p.x, rawH: p.h,
        vx: 0, vh: 0, born: t, seen: t, frames: 1, extra: p.extra,
      });
    });
    return this.tracks;
  }

  reset() {
    this.tracks = [];
  }
}

export class Engine {
  /** @param {(bytes:number[])=>void} send  receives raw MIDI messages */
  constructor(send, config = {}) {
    this.send = send;
    this.cfg = { ...DEFAULT_CONFIG, ...config, cc: { ...DEFAULT_CC, ...config.cc } };
    this.hands = new Map();
    this.noteCounts = new Map();
    this.ccState = new Map();
    this.heldKeys = new Array(24).fill(null);
    this.padNotes = new Map();
    this.buttons = new Array(8).fill(false);
    this.knobs = new Array(8).fill(64);
    this.lastEvent = '';
  }

  get ch() {
    return clamp(this.cfg.channel, 1, 16) - 1;
  }

  // ── configuration ────────────────────────────────────────────────────────
  setConfig(patch) {
    const musical = ['channel', 'key', 'scale', 'octave', 'regions', 'mode', 'twoHand', 'cc'];
    if (musical.some((k) => k in patch)) this.releaseAll();
    if ('channel' in patch || 'cc' in patch) this.ccState.clear();
    this.cfg = { ...this.cfg, ...patch, cc: { ...this.cfg.cc, ...patch.cc } };
  }

  // ── low-level MIDI ───────────────────────────────────────────────────────
  noteOn(n, vel) {
    this.noteCounts.set(n, (this.noteCounts.get(n) ?? 0) + 1);
    this.send([0x90 | this.ch, n, clamp(vel, 1, 127)]);
  }

  noteOff(n) {
    const c = (this.noteCounts.get(n) ?? 0) - 1;
    if (c > 0) return void this.noteCounts.set(n, c);
    this.noteCounts.delete(n);
    if (c === 0) this.send([0x80 | this.ch, n, 0]);
  }

  cc(num, val) {
    val = clamp(Math.round(val), 0, 127);
    if (this.ccState.get(num) === val) return;
    this.ccState.set(num, val);
    this.send([0xb0 | this.ch, num, val]);
  }

  /** Stop every sounding note and forget hand state (hands re-strike next frame). */
  releaseAll() {
    for (const n of this.noteCounts.keys()) this.send([0x80 | this.ch, n, 0]);
    this.noteCounts.clear();
    this.padNotes.clear();
    this.heldKeys.fill(null);
    for (const hand of this.hands.values()) {
      if (hand.inField && this.cfg.mode === 'mod') this.cc(this.cfg.cc.regionBase + 2 * hand.region, 0);
      Object.assign(hand, { inField: false, region: -1, notes: [], role: null });
    }
  }

  panic() {
    this.releaseAll();
    this.send([0xb0 | this.ch, 123, 0]);
    this.lastEvent = 'PANIC · all notes off';
  }

  // ── hands ────────────────────────────────────────────────────────────────
  update(tracks, t) {
    const live = new Set(tracks.map((tr) => tr.id));
    for (const [id, hand] of this.hands) {
      if (live.has(id)) continue;
      if (hand.inField) this.exitField(hand);
      this.hands.delete(id);
    }
    for (const tr of tracks) {
      let hand = this.hands.get(tr.id);
      if (!hand) {
        hand = { id: tr.id, born: t, role: null, inField: false, region: -1, notes: [], strikeH: 0, strikeT: 0 };
        this.hands.set(tr.id, hand);
      }
      Object.assign(hand, { x: tr.x, h: tr.h, vx: tr.vx, vh: tr.vh, frames: tr.frames });
    }
    this.assignRoles();
    for (const hand of this.hands.values()) {
      if (hand.role === 'play') this.stepPlay(hand, t);
      else this.stepSculpt(hand);
    }
    const lead = this.leadHand();
    if (lead) this.express(lead);
  }

  assignRoles() {
    const hands = [...this.hands.values()];
    if (this.cfg.twoHand === 'play') return hands.forEach((h) => (h.role = 'play'));
    let player = hands.find((h) => h.role === 'play');
    if (!player) player = hands.sort((a, b) => a.born - b.born || a.id - b.id)[0];
    for (const h of hands) {
      const role = h === player ? 'play' : 'sculpt';
      if (h.role === 'play' && role !== 'play' && h.inField) this.exitField(h);
      h.role = role;
    }
  }

  /** The playing hand that struck most recently drives the expression CCs. */
  leadHand() {
    let lead = null;
    for (const h of this.hands.values()) {
      if (h.role === 'play' && h.inField && (!lead || h.strikeT > lead.strikeT)) lead = h;
    }
    return lead;
  }

  regionPos(hand) {
    return clamp(hand.x, 0, 0.9999) * this.cfg.regions;
  }

  stepPlay(hand, t) {
    const { ceiling } = this.cfg;
    const wasIn = hand.inField;
    const inNow = hand.frames >= 2 && hand.h < ceiling + (wasIn ? 0.02 : -0.02);
    if (!inNow) {
      if (wasIn) this.exitField(hand);
      return;
    }
    const pos = this.regionPos(hand);
    let r = Math.floor(pos);
    if (wasIn && r !== hand.region) {
      // Hysteresis: must travel a little past the boundary before the region changes.
      const edge = r > hand.region ? hand.region + 1 : hand.region;
      if (Math.abs(pos - edge) < 0.12) r = hand.region;
    }
    if (!wasIn) {
      hand.inField = true;
      this.enterRegion(hand, r, strikeVelocity(Math.hypot(hand.vx, hand.vh)), t, 'STRIKE');
    } else if (r !== hand.region) {
      this.enterRegion(hand, r, strikeVelocity(Math.abs(hand.vx) * 1.5), t, 'GLIDE');
    }
    hand.strikeH = Math.min(hand.strikeH, hand.h);
  }

  enterRegion(hand, r, vel, t, gesture) {
    const cfg = this.cfg;
    const old = hand.notes;
    const oldRegion = hand.region;
    hand.notes = regionNotes(cfg, r);
    for (const n of hand.notes) this.noteOn(n, vel);
    for (const n of old) this.noteOff(n); // new note first → legato glide
    if (cfg.mode === 'mod') {
      if (oldRegion >= 0) this.cc(cfg.cc.regionBase + 2 * oldRegion, 0);
      this.cc(cfg.cc.regionBase + 2 * r, 127);
    }
    Object.assign(hand, { region: r, strikeH: hand.h, strikeT: t, lastVel: vel });
    this.lastEvent = cfg.mode === 'mod'
      ? `${gesture} region ${r + 1}`
      : `${gesture} ${regionLabel(cfg, r)} · vel ${vel}`;
  }

  exitField(hand) {
    const wasLead = this.leadHand() === hand;
    for (const n of hand.notes) this.noteOff(n);
    if (this.cfg.mode === 'mod' && hand.region >= 0) this.cc(this.cfg.cc.regionBase + 2 * hand.region, 0);
    Object.assign(hand, { inField: false, region: -1, notes: [] });
    if (wasLead && !this.leadHand()) {
      this.cc(this.cfg.cc.pulse, 0);
      this.cc(this.cfg.cc.sway, 64);
    }
  }

  express(hand) {
    const { cc, ceiling, mode } = this.cfg;
    const y = hand.h / ceiling;
    const span = ceiling - hand.strikeH;
    this.cc(cc.press, to7(1 - y));
    this.cc(cc.pulse, span > 0.05 ? to7((hand.h - hand.strikeH) / span) : 0);
    this.cc(cc.sway, to7(this.regionPos(hand) - hand.region));
    this.cc(cc.x, to7(hand.x));
    this.cc(cc.y, to7(y));
    if (mode === 'mod') this.cc(cc.regionBase + 2 * hand.region + 1, to7(y));
  }

  stepSculpt(hand) {
    if (hand.frames < 2) return;
    this.cc(this.cfg.cc.sculptX, to7(hand.x));
    this.cc(this.cfg.cc.sculptY, to7(hand.h));
  }

  // ── keys ─────────────────────────────────────────────────────────────────
  // 0-7: lower pads (a s d f j k l ;), 8-15: upper pads (q w e r u i o p),
  // 16-23: buttons (z x c v n m , .).
  keyDown(i) {
    if (this.heldKeys[i]) return;
    if (i < 16) {
      this.heldKeys[i] = { type: 'pad', index: i };
      this.padDown(i);
    } else {
      this.heldKeys[i] = { type: 'button', index: i - 16 };
      this.buttonDown(i - 16);
    }
  }

  keyUp(i) {
    const held = this.heldKeys[i];
    if (!held) return;
    this.heldKeys[i] = null;
    if (held.type === 'pad') this.padUp(held.index);
    else this.buttonUp(held.index);
  }

  padDown(p, velocity = this.cfg.padVelocity) {
    if (this.padNotes.has(p)) return;
    const n = padNote(this.cfg, p);
    this.padNotes.set(p, n);
    this.noteOn(n, velocity);
    this.lastEvent = `PAD ${p + 1} · ${noteName(n)}`;
  }

  padUp(p) {
    if (!this.padNotes.has(p)) return;
    this.noteOff(this.padNotes.get(p));
    this.padNotes.delete(p);
  }

  buttonDown(i) {
    this.setButton(i, this.cfg.buttonMode === 'toggle' ? !this.buttons[i] : true);
  }

  /** Flip a button regardless of toggle/momentary mode (used by external pads). */
  buttonToggle(i) {
    this.setButton(i, !this.buttons[i]);
  }

  /** Put a button in a given state; does nothing if it is already there. */
  buttonSet(i, on) {
    if (this.buttons[i] !== on) this.setButton(i, on);
  }

  setButton(i, on) {
    this.buttons[i] = on;
    this.cc(this.cfg.cc.buttonBase + i, on ? 127 : 0);
    this.lastEvent = `BUTTON ${i + 1} ${on ? 'on' : 'off'} · CC ${this.cfg.cc.buttonBase + i}`;
  }

  buttonUp(i) {
    if (this.cfg.buttonMode === 'toggle') return;
    this.buttons[i] = false;
    this.cc(this.cfg.cc.buttonBase + i, 0);
  }

  setKnob(i, v) {
    this.knobs[i] = clamp(Math.round(v), 0, 127);
    this.cc(this.cfg.cc.knobBase + i, this.knobs[i]);
    this.lastEvent = `KNOB ${i + 1} · CC ${this.cfg.cc.knobBase + i} = ${this.knobs[i]}`;
  }

  /** Which regions are currently held, for drawing. */
  activeRegions() {
    const set = new Set();
    for (const h of this.hands.values()) if (h.inField) set.add(h.region);
    return set;
  }
}
