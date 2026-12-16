// External controllers → on-screen hardware. Pure: bytes in, an action out.
//
// A profile describes one controller. Every field is optional:
//   padNotes     {note: pad}   notes that play pads (velocity passed through)
//   buttonNotes  [note × 8]    notes that toggle buttons 1-8 on each press
//   ccChannel    1-16          channel the CC fields below listen on
//   knobCcs      [cc × 8]      absolute CCs for knobs 1-8
//   padCcs       [cc × 16]     CCs that play pads 1-16 (value > 0 = down, 0 = up)
//   switchCcs    [cc × 8]      CCs that set buttons 1-8 (upper half = on)
// Pads are numbered 1-8 along the lower row and 9-16 along the upper row (0-based here).

const range = (start, count) => Array.from({ length: count }, (_, i) => start + i);
const whiteKeysFrom = (start, count) => {
  const keys = [];
  for (let n = start; keys.length < count; n++) if (![1, 3, 6, 8, 10].includes(n % 12)) keys.push(n);
  return keys;
};

// Arturia MiniLab 3. Note names follow Arturia's convention (middle C = C3 = 60).
const LEFT_PADS = [0, 1, 2, 3, 8, 9, 10, 11];
const RIGHT_PADS = [4, 5, 6, 7, 12, 13, 14]; // D3-C4 is seven white keys; pad 16 has no key
export const MINILAB3 = {
  name: 'Arturia MiniLab 3',
  matches: (port) => /minilab ?3.*midi/i.test(port),
  padNotes: Object.fromEntries([
    ...whiteKeysFrom(48, 8).map((note, i) => [note, LEFT_PADS[i]]), // C2 … C3
    ...whiteKeysFrom(62, 7).map((note, i) => [note, RIGHT_PADS[i]]), // D3 … C4
  ]),
  buttonNotes: range(36, 8), // pads C1 … G1
  ccChannel: 1,
  knobCcs: [86, 87, 89, 90, 110, 111, 116, 117],
};

// Novation Launch Control XL 3 in its fixed Default Mode (Custom Mode slot 16).
// From the user guide appendix: everything is a CC on channel 16 — encoders 13-36
// (row 1 = 13-20), faders 5-12, buttons 37-52 — sent on the main "MIDI" USB port.
export const LCXL3 = {
  name: 'Novation Launch Control XL 3',
  matches: (port) => /lcxl ?3|launch control xl/i.test(port) && !/daw|din/i.test(port),
  ccChannel: 16,
  knobCcs: range(13, 8), // top encoder row
  padCcs: [...range(45, 8), ...range(37, 8)], // lower button row → pads 1-8, upper → 9-16
  switchCcs: range(5, 8), // faders: above half-way = button on
};

export const PROFILES = [MINILAB3, LCXL3];

/** True for a port that belongs to a known controller (used by the "auto" input). */
export const isKnownController = (port) => PROFILES.some((p) => p.matches(port));

function translateWith(p, type, channel, d1, d2) {
  if (type === 0x90 && d2 > 0) {
    if (p.padNotes && d1 in p.padNotes) return { type: 'padDown', index: p.padNotes[d1], value: d2 };
    const button = p.buttonNotes?.indexOf(d1) ?? -1;
    if (button >= 0) return { type: 'buttonToggle', index: button };
  } else if (type === 0x80 || type === 0x90) {
    if (p.padNotes && d1 in p.padNotes) return { type: 'padUp', index: p.padNotes[d1] };
  } else if (type === 0xb0 && channel === p.ccChannel) {
    const knob = p.knobCcs?.indexOf(d1) ?? -1;
    if (knob >= 0) return { type: 'knob', index: knob, value: d2 };
    const pad = p.padCcs?.indexOf(d1) ?? -1;
    if (pad >= 0) return d2 > 0 ? { type: 'padDown', index: pad } : { type: 'padUp', index: pad };
    const sw = p.switchCcs?.indexOf(d1) ?? -1;
    if (sw >= 0) return { type: 'buttonSet', index: sw, value: d2 >= 64 };
  }
  return null;
}

/**
 * The profiles never claim the same message, so every profile is tried: any
 * known controller works on any selected port.
 * @returns {{type:'padDown'|'padUp'|'knob'|'buttonToggle'|'buttonSet', index:number, value?:number|boolean}|null}
 */
export function translate(bytes, profiles = PROFILES) {
  const [status, d1, d2 = 0] = bytes;
  for (const profile of [].concat(profiles)) {
    const action = translateWith(profile, status & 0xf0, (status & 0x0f) + 1, d1, d2);
    if (action) return action;
  }
  return null;
}
