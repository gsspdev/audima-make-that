import test from 'node:test';
import assert from 'node:assert/strict';
import { Engine, HandTracks, strikeVelocity } from '../src/engine.js';
import { scaleNote, regionLabel, regionNotes, padNote } from '../src/theory.js';

const B3 = 59;

function rig(config) {
  const out = [];
  const engine = new Engine((m) => out.push(m), config);
  const tracks = new HandTracks();
  let t = 0;
  /** Feed one camera frame (33 ms) of raw hand points. */
  const frame = (...points) => {
    t += 33;
    engine.update(tracks.update(points, t), t);
  };
  /** Hold the same points long enough for smoothing to settle. */
  const settle = (...points) => {
    for (let i = 0; i < 12; i++) frame(...points);
  };
  const notes = () => out.filter((m) => (m[0] & 0xe0) === 0x80).map((m) => [m[0] & 0xf0, m[1]]);
  const ccs = (num) => out.filter((m) => (m[0] & 0xf0) === 0xb0 && m[1] === num).map((m) => m[2]);
  return { out, engine, frame, settle, notes, ccs };
}

test('theory: B minor scale, chords and pads', () => {
  assert.equal(scaleNote(11, 'minor', 3, 0), B3);
  assert.equal(scaleNote(11, 'minor', 3, 7), B3 + 12);
  const cfg = { key: 11, scale: 'minor', octave: 3, mode: 'chords' };
  assert.deepEqual(regionNotes(cfg, 0), [59, 62, 66]);
  assert.deepEqual([0, 1, 2].map((i) => regionLabel(cfg, i)), ['Bm', 'C♯°', 'D']);
  assert.equal(padNote(cfg, 0), B3 - 12);
});

test('strike: a hand entering the field plays the note of its region', () => {
  const r = rig();
  r.settle({ x: 0.05, h: 0.95 }); // above the ceiling: silent
  assert.deepEqual(r.notes(), []);
  r.settle({ x: 0.05, h: 0.4 });
  assert.deepEqual(r.notes(), [[0x90, B3]]);
});

test('strike velocity grows with hand speed', () => {
  assert.ok(strikeVelocity(3) > strikeVelocity(0.5));
  const slow = rig();
  slow.settle({ x: 0.05, h: 0.95 });
  for (let h = 0.95; h > 0.5; h -= 0.01) slow.frame({ x: 0.05, h });
  const fast = rig();
  fast.settle({ x: 0.05, h: 0.95 });
  for (let h = 0.95; h > 0.3; h -= 0.08) fast.frame({ x: 0.05, h });
  const vel = (r) => r.out.find((m) => m[0] === 0x90)[2];
  assert.ok(vel(fast) > vel(slow) + 20, `fast ${vel(fast)} vs slow ${vel(slow)}`);
});

test('glide: crossing into the next region is legato (new on before old off)', () => {
  const r = rig();
  r.settle({ x: 0.05, h: 0.4 });
  r.settle({ x: 0.2, h: 0.4 }); // region 2 of 8
  assert.deepEqual(r.notes(), [[0x90, 59], [0x90, 61], [0x80, 59]]);
});

test('hysteresis: hovering on a boundary does not retrigger', () => {
  const r = rig();
  r.settle({ x: 0.1, h: 0.4 });
  for (let i = 0; i < 20; i++) r.frame({ x: i % 2 ? 0.122 : 0.128, h: 0.4 });
  assert.equal(r.notes().length, 1);
});

test('lifting the hand out of the field releases the note and resets pulse/sway', () => {
  const r = rig();
  r.settle({ x: 0.05, h: 0.4 });
  r.settle({ x: 0.05, h: 0.95 });
  assert.deepEqual(r.notes(), [[0x90, B3], [0x80, B3]]);
  assert.equal(r.ccs(35).at(-1), 0);
  assert.equal(r.ccs(37).at(-1), 64);
});

test('a hand that vanishes releases its note after the grace period', () => {
  const r = rig();
  r.settle({ x: 0.05, h: 0.4 });
  r.frame(); // one dropped detection: still held
  assert.equal(r.notes().length, 1);
  r.settle();
  assert.deepEqual(r.notes().at(-1), [0x80, B3]);
});

test('press, pulse and sway follow the hand', () => {
  const r = rig();
  r.settle({ x: 0.0625, h: 0.2 });
  assert.ok(Math.abs(r.ccs(36).at(-1) - 95) <= 2, 'press ≈ 75% near the bottom');
  assert.ok(Math.abs(r.ccs(37).at(-1) - 64) <= 2, 'sway centred in the region');
  assert.equal(r.ccs(35).at(-1) ?? 0, 0);
  r.settle({ x: 0.0625, h: 0.5 }); // raise the hand
  assert.ok(Math.abs(r.ccs(35).at(-1) - 64) <= 3, 'pulse ≈ half way to the ceiling');
  assert.ok(r.ccs(36).at(-1) < 60, 'press drops as the hand rises');
  r.settle({ x: 0.11, h: 0.5 });
  assert.ok(r.ccs(37).at(-1) > 100, 'sway rises toward the right edge of the region');
  assert.equal(r.notes().length, 1, 'still the same note');
});

test('chords mode plays a triad', () => {
  const r = rig({ mode: 'chords' });
  r.settle({ x: 0.05, h: 0.4 });
  assert.deepEqual(r.notes(), [[0x90, 59], [0x90, 62], [0x90, 66]]);
});

test('mod mode sends a trigger CC on entry and a follow CC with height', () => {
  const r = rig({ mode: 'mod', regions: 4 });
  r.settle({ x: 0.3, h: 0.4 }); // region 2 → CC 75 / 76
  assert.deepEqual(r.notes(), []);
  assert.deepEqual(r.ccs(75), [127]);
  assert.ok(Math.abs(r.ccs(76).at(-1) - 64) <= 2);
  r.settle({ x: 0.3, h: 0.95 });
  assert.deepEqual(r.ccs(75), [127, 0]);
});

test('sculpt: the second hand sends its own CCs and plays no notes', () => {
  const r = rig();
  r.settle({ x: 0.05, h: 0.4 });
  r.settle({ x: 0.05, h: 0.4 }, { x: 0.9, h: 0.5 });
  assert.equal(r.notes().length, 1);
  assert.ok(Math.abs(r.ccs(16).at(-1) - 114) <= 2);
  assert.ok(Math.abs(r.ccs(17).at(-1) - 64) <= 2);
  // When the playing hand leaves, the remaining hand takes over as the player.
  r.settle({ x: 0.9, h: 0.5 });
  assert.deepEqual(r.notes().at(-1), [0x90, scaleNote(11, 'minor', 3, 7)]);
});

test('two-hand play mode: both hands play notes', () => {
  const r = rig({ twoHand: 'play' });
  r.settle({ x: 0.05, h: 0.4 }, { x: 0.9, h: 0.4 });
  assert.deepEqual(r.notes().map((n) => n[1]).sort(), [59, 71]);
});

test('keys: lower row plays pads 1-8, upper row pads 9-16, both at once', () => {
  const r = rig();
  const p9 = scaleNote(11, 'minor', 2, 8);
  const p16 = scaleNote(11, 'minor', 2, 15);
  r.engine.keyDown(0); // a
  r.engine.keyDown(0); // key repeat is ignored
  r.engine.keyDown(8); // q
  r.engine.keyDown(15); // p
  r.engine.keyUp(0);
  r.engine.keyUp(8);
  r.engine.keyUp(15);
  assert.deepEqual(r.notes(),
    [[0x90, 47], [0x90, p9], [0x90, p16], [0x80, 47], [0x80, p9], [0x80, p16]]);
});

test('keys: the bottom row drives buttons 1-8 and plays no notes', () => {
  const r = rig();
  r.engine.keyDown(16); // z
  r.engine.keyUp(16);
  r.engine.keyDown(23); // .
  r.engine.keyUp(23);
  assert.deepEqual(r.notes(), []);
  assert.deepEqual(r.ccs(102), [127]);
  assert.deepEqual(r.ccs(109), [127]);
  assert.deepEqual(r.engine.buttons, [true, false, false, false, false, false, false, true]);
});

test('keys: buttons toggle or act momentarily, knobs send CC 20-27', () => {
  const r = rig();
  r.engine.keyDown(19);
  r.engine.keyUp(19);
  r.engine.keyDown(19);
  r.engine.keyUp(19);
  assert.deepEqual(r.ccs(105), [127, 0]);
  r.engine.setConfig({ buttonMode: 'momentary' });
  r.engine.keyDown(16);
  r.engine.keyUp(16);
  assert.deepEqual(r.ccs(102), [127, 0]);
  r.engine.setKnob(7, 99);
  assert.deepEqual(r.ccs(27), [99]);
});

test('changing key releases held notes, and channel is respected', () => {
  const r = rig({ channel: 5 });
  r.settle({ x: 0.05, h: 0.4 });
  r.engine.setConfig({ key: 0 });
  r.settle({ x: 0.05, h: 0.4 });
  assert.deepEqual(r.out.filter((m) => (m[0] & 0xe0) === 0x80).map((m) => [m[0], m[1]]),
    [[0x94, 59], [0x84, 59], [0x94, 48]]);
});

test('tracks keep their ids when two hands move', () => {
  const tracks = new HandTracks();
  let a = tracks.update([{ x: 0.2, h: 0.5 }, { x: 0.8, h: 0.5 }], 0);
  const [left, right] = a.map((t) => t.id);
  a = tracks.update([{ x: 0.75, h: 0.5 }, { x: 0.25, h: 0.5 }], 33); // detection order flips
  assert.equal(a.find((t) => t.x < 0.5).id, left);
  assert.equal(a.find((t) => t.x > 0.5).id, right);
});
