import test from 'node:test';
import assert from 'node:assert/strict';
import { translate, isKnownController, MINILAB3, LCXL3 } from '../src/midi-in.js';
import { Engine } from '../src/engine.js';

const on = (note, vel = 90, ch = 1) => [0x90 | (ch - 1), note, vel];
const off = (note, ch = 1) => [0x80 | (ch - 1), note, 0];
const padFor = (note) => translate(on(note))?.index + 1; // 1-based pad number

test('white keys C2-C3 play the left pads, D3-C4 the right pads', () => {
  // Arturia naming: C2 = 48, C3 = 60, D3 = 62, C4 = 72.
  assert.deepEqual([48, 50, 52, 53, 55, 57, 59, 60].map(padFor), [1, 2, 3, 4, 9, 10, 11, 12]);
  assert.deepEqual([62, 64, 65, 67, 69, 71, 72].map(padFor), [5, 6, 7, 8, 13, 14, 15]);
  assert.equal(Object.keys(MINILAB3.padNotes).length, 15);
});

test('black keys and notes outside the range do nothing', () => {
  for (const note of [49, 51, 61, 63, 70, 47, 73]) assert.equal(translate(on(note)), null);
});

test('key velocity is passed on, and release (either form) lifts the pad', () => {
  assert.deepEqual(translate(on(48, 33)), { type: 'padDown', index: 0, value: 33 });
  assert.deepEqual(translate(off(48)), { type: 'padUp', index: 0 });
  assert.deepEqual(translate(on(48, 0)), { type: 'padUp', index: 0 });
});

test('the eight knob CCs on channel 1 map to knobs 1-8 in order', () => {
  const ccs = [86, 87, 89, 90, 110, 111, 116, 117];
  assert.deepEqual(ccs.map((cc) => translate([0xb0, cc, 77])), ccs.map((_, index) => ({ type: 'knob', index, value: 77 })));
  assert.equal(translate([0xb1, 86, 77]), null, 'other channels are ignored');
  assert.equal(translate([0xb0, 88, 77]), null, 'other controllers are ignored');
});

test('pads C1-G1 toggle buttons 1-8 on press only, on any channel', () => {
  assert.deepEqual([36, 37, 38, 39, 40, 41, 42, 43].map((n) => translate(on(n, 100, 10))),
    [0, 1, 2, 3, 4, 5, 6, 7].map((index) => ({ type: 'buttonToggle', index })));
  assert.equal(translate(off(36, 10)), null);
  assert.equal(translate([0xa9, 36, 50]), null, 'pad pressure is ignored');
});

const cc16 = (num, value) => [0xbf, num, value]; // control change on channel 16

test('Launch Control XL 3: top encoder row drives knobs 1-8', () => {
  assert.deepEqual([13, 14, 15, 16, 17, 18, 19, 20].map((n) => translate(cc16(n, 99))),
    [0, 1, 2, 3, 4, 5, 6, 7].map((index) => ({ type: 'knob', index, value: 99 })));
  assert.equal(translate(cc16(21, 99)), null, 'encoder rows 2 and 3 are unused');
  assert.equal(translate(cc16(36, 99)), null);
  assert.equal(translate([0xb0, 13, 99]), null, 'only channel 16');
});

test('Launch Control XL 3: button rows play the pads, lower row 1-8 and upper row 9-16', () => {
  const pad = (n) => translate(cc16(n, 127)).index + 1;
  assert.deepEqual([45, 46, 47, 48, 49, 50, 51, 52].map(pad), [1, 2, 3, 4, 5, 6, 7, 8]);
  assert.deepEqual([37, 38, 39, 40, 41, 42, 43, 44].map(pad), [9, 10, 11, 12, 13, 14, 15, 16]);
  assert.deepEqual(translate(cc16(45, 127)), { type: 'padDown', index: 0 });
  assert.deepEqual(translate(cc16(45, 0)), { type: 'padUp', index: 0 });
});

test('Launch Control XL 3: faders switch buttons 1-8 on above half-way', () => {
  assert.deepEqual(translate(cc16(5, 127)), { type: 'buttonSet', index: 0, value: true });
  assert.deepEqual(translate(cc16(12, 64)), { type: 'buttonSet', index: 7, value: true });
  assert.deepEqual(translate(cc16(12, 63)), { type: 'buttonSet', index: 7, value: false });
});

test('controllers are recognised by port name; DAW and DIN ports are left alone', () => {
  assert.ok(MINILAB3.matches('Minilab3 MIDI'));
  assert.ok(!MINILAB3.matches('Minilab3 MCU/HUI'));
  assert.ok(LCXL3.matches('LCXL3 1 MIDI Out'));
  assert.ok(LCXL3.matches('Launch Control XL 3 MIDI'));
  assert.ok(!LCXL3.matches('LCXL3 1 DAW Out'));
  assert.ok(!LCXL3.matches('LCXL3 1 To DIN Out 2'));
  assert.ok(!isKnownController('IAC Driver Bus 1'));
});

test('engine: buttonSet only sends when the state changes', () => {
  const out = [];
  const engine = new Engine((m) => out.push(m));
  engine.buttonSet(0, true);
  engine.buttonSet(0, true);
  engine.buttonSet(0, false);
  engine.buttonSet(0, false);
  assert.deepEqual(out, [[0xb0, 102, 127], [0xb0, 102, 0]]);
  assert.deepEqual(engine.buttons[0], false);
});

test('engine: buttonToggle flips even in momentary mode; padDown takes a velocity', () => {
  const out = [];
  const engine = new Engine((m) => out.push(m), { buttonMode: 'momentary' });
  engine.buttonToggle(2);
  engine.buttonToggle(2);
  engine.padDown(0, 33);
  engine.padUp(0);
  assert.deepEqual(out, [[0xb0, 104, 127], [0xb0, 104, 0], [0x90, 47, 33], [0x80, 47, 0]]);
});
