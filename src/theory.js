// Scale / chord maths: keeps every region and pad in key.

export const NOTE_NAMES = ['C', 'C♯', 'D', 'E♭', 'E', 'F', 'F♯', 'G', 'A♭', 'A', 'B♭', 'B'];

export const SCALES = {
  major: [0, 2, 4, 5, 7, 9, 11],
  minor: [0, 2, 3, 5, 7, 8, 10],
  dorian: [0, 2, 3, 5, 7, 9, 10],
  phrygian: [0, 1, 3, 5, 7, 8, 10],
  lydian: [0, 2, 4, 6, 7, 9, 11],
  mixolydian: [0, 2, 4, 5, 7, 9, 10],
  'harmonic minor': [0, 2, 3, 5, 7, 8, 11],
  'major pentatonic': [0, 2, 4, 7, 9],
  'minor pentatonic': [0, 3, 5, 7, 10],
  blues: [0, 3, 5, 6, 7, 10],
  chromatic: [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11],
};

const clampNote = (n) => Math.max(0, Math.min(127, n));

/** MIDI note for a scale degree (0 = root in `octave`, degrees keep climbing through octaves). */
export function scaleNote(key, scale, octave, degree) {
  const ints = SCALES[scale] ?? SCALES.minor;
  const oct = Math.floor(degree / ints.length);
  const step = ((degree % ints.length) + ints.length) % ints.length;
  return clampNote(12 * (octave + 1) + key + 12 * oct + ints[step]);
}

/** Notes played by region `i`: one scale note, or a triad stacked in scale thirds. */
export function regionNotes(cfg, i) {
  if (cfg.mode === 'chords') {
    return [0, 2, 4].map((d) => scaleNote(cfg.key, cfg.scale, cfg.octave, i + d));
  }
  if (cfg.mode === 'notes') return [scaleNote(cfg.key, cfg.scale, cfg.octave, i)];
  return [];
}

/** Pads run up the scale starting one octave below the regions. */
export function padNote(cfg, pad) {
  return scaleNote(cfg.key, cfg.scale, cfg.octave - 1, pad);
}

export function noteName(n) {
  return `${NOTE_NAMES[n % 12]}${Math.floor(n / 12) - 1}`;
}

function chordName(notes) {
  const root = NOTE_NAMES[notes[0] % 12];
  const a = notes[1] - notes[0];
  const b = notes[2] - notes[0];
  if (a === 4 && b === 7) return root;
  if (a === 3 && b === 7) return `${root}m`;
  if (a === 3 && b === 6) return `${root}°`;
  if (a === 4 && b === 8) return `${root}+`;
  if (a === 5 && b === 7) return `${root}sus4`;
  if (a === 2 && b === 7) return `${root}sus2`;
  return `${root}·`;
}

export function regionLabel(cfg, i) {
  const notes = regionNotes(cfg, i);
  if (cfg.mode === 'mod') return `M${i + 1}`;
  if (cfg.mode === 'chords') return chordName(notes);
  return noteName(notes[0]);
}
