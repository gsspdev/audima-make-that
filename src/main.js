import { Engine, HandTracks, DEFAULT_CONFIG, DEFAULT_CC } from './engine.js';
import { SCALES, NOTE_NAMES, regionLabel, padNote, noteName } from './theory.js';
import { Synth } from './synth.js';
import { MidiPorts } from './midi.js';
import { translate, isKnownController } from './midi-in.js';
import { Tracker } from './tracker.js';

const $ = (sel) => document.querySelector(sel);
const el = (tag, cls, html = '') => {
  const node = document.createElement(tag);
  if (cls) node.className = cls;
  node.innerHTML = html;
  return node;
};

// Index 0-7: lower pads, 8-15: upper pads, 16-23: buttons (the engine's key order).
const KEY_CODES = [
  'KeyA', 'KeyS', 'KeyD', 'KeyF', 'KeyJ', 'KeyK', 'KeyL', 'Semicolon',
  'KeyQ', 'KeyW', 'KeyE', 'KeyR', 'KeyU', 'KeyI', 'KeyO', 'KeyP',
  'KeyZ', 'KeyX', 'KeyC', 'KeyV', 'KeyN', 'KeyM', 'Comma', 'Period',
];
const KEY_LABELS = [
  'A', 'S', 'D', 'F', 'J', 'K', 'L', ';',
  'Q', 'W', 'E', 'R', 'U', 'I', 'O', 'P',
  'Z', 'X', 'C', 'V', 'N', 'M', ',', '.',
];
const LED_COUNT = 80;
const PRESET_FIELDS = ['key', 'scale', 'octave', 'regions', 'mode', 'twoHand'];
const SAVED_FIELDS = [...PRESET_FIELDS, 'channel', 'ceiling', 'buttonMode', 'cc'];
const FACTORY_PRESETS = [
  { name: 'B minor keys', key: 11, scale: 'minor', octave: 3, regions: 8, mode: 'notes', twoHand: 'sculpt' },
  { name: 'Chord wash', key: 11, scale: 'minor', octave: 3, regions: 4, mode: 'chords', twoHand: 'sculpt' },
  { name: 'Penta lead', key: 4, scale: 'minor pentatonic', octave: 4, regions: 12, mode: 'notes', twoHand: 'sculpt' },
  { name: 'Filter sweep', key: 11, scale: 'minor', octave: 3, regions: 1, mode: 'mod', twoHand: 'sculpt' },
  { name: 'Mod quad', key: 11, scale: 'minor', octave: 3, regions: 4, mode: 'mod', twoHand: 'sculpt' },
  { name: 'Two-hand duo', key: 0, scale: 'major', octave: 3, regions: 8, mode: 'notes', twoHand: 'play' },
];
const CC_ROWS = [
  ['press', 'Press'], ['pulse', 'Pulse'], ['sway', 'Sway'],
  ['x', 'Hand X'], ['y', 'Hand height'],
  ['sculptX', 'Sculpt X'], ['sculptY', 'Sculpt height'],
  ['knobBase', 'Knobs from'], ['buttonBase', 'Buttons from'], ['regionBase', 'Mod regions from'],
];

const load = (key, fallback) => {
  try {
    return JSON.parse(localStorage.getItem(key)) ?? fallback;
  } catch {
    return fallback;
  }
};

// ── core objects ────────────────────────────────────────────────────────────
const synth = new Synth();
const midi = new MidiPorts(renderMidi, onMidiIn, isKnownController);
const tracker = new Tracker($('#video'));
const handTracks = new HandTracks();
const activity = $('#activity');
let activityTimer = 0;

const engine = new Engine((bytes) => {
  midi.send(bytes);
  synth.midi(bytes, engine.cfg.cc);
  activity.classList.add('on');
  clearTimeout(activityTimer);
  activityTimer = setTimeout(() => activity.classList.remove('on'), 60);
}, load('drift.config', {}));

let presets = load('drift.presets', FACTORY_PRESETS);
let presetIndex = load('drift.presetIndex', 0);
let mouse = null;

/** A message from the hardware controller: play the matching on-screen control. */
function onMidiIn(bytes) {
  const action = translate(bytes);
  if (!action) return;
  // Browsers only start audio after a click or key press in the page.
  if (navigator.userActivation?.hasBeenActive) synth.resume();
  if (action.type === 'padDown') engine.padDown(action.index, action.value);
  else if (action.type === 'padUp') engine.padUp(action.index);
  else if (action.type === 'buttonToggle') engine.buttonToggle(action.index);
  else if (action.type === 'buttonSet') engine.buttonSet(action.index, action.value);
  else if (action.type === 'knob') {
    engine.setKnob(action.index, action.value);
    renderKnobs();
  }
}

function persist() {
  const saved = Object.fromEntries(SAVED_FIELDS.map((k) => [k, engine.cfg[k]]));
  localStorage.setItem('drift.config', JSON.stringify(saved));
  localStorage.setItem('drift.presets', JSON.stringify(presets));
  localStorage.setItem('drift.presetIndex', JSON.stringify(presetIndex));
}

function configure(patch) {
  engine.setConfig(patch);
  persist();
  syncControls();
}

// ── hardware panel ──────────────────────────────────────────────────────────
const knobEls = Array.from({ length: 8 }, (_, i) => {
  const knob = el('div', 'knob', `<div class="dial" role="slider" aria-label="Knob ${i + 1}" tabindex="0"></div><output></output><span></span>`);
  const dial = knob.firstChild;
  const set = (v) => {
    synth.resume();
    engine.setKnob(i, v);
    renderKnobs();
  };
  let drag = null;
  dial.addEventListener('pointerdown', (e) => {
    dial.setPointerCapture(e.pointerId);
    drag = { y: e.clientY, v: engine.knobs[i] };
  });
  dial.addEventListener('pointermove', (e) => drag && set(drag.v + (drag.y - e.clientY) * 0.8));
  dial.addEventListener('pointerup', () => (drag = null));
  dial.addEventListener('wheel', (e) => {
    e.preventDefault();
    set(engine.knobs[i] - Math.sign(e.deltaY) * 2);
  }, { passive: false });
  dial.addEventListener('dblclick', () => set(64));
  dial.addEventListener('keydown', (e) => {
    if (e.key === 'ArrowUp' || e.key === 'ArrowRight') set(engine.knobs[i] + 1);
    else if (e.key === 'ArrowDown' || e.key === 'ArrowLeft') set(engine.knobs[i] - 1);
    else return;
    e.preventDefault();
  });
  $('#knobs').append(knob);
  return knob;
});

function hold(node, down, up) {
  node.addEventListener('pointerdown', (e) => {
    node.setPointerCapture(e.pointerId);
    synth.resume();
    down();
  });
  node.addEventListener('pointerup', up);
  node.addEventListener('pointercancel', up);
}

const padEls = [];
for (const p of [...Array(8).keys()].map((i) => i + 8).concat([...Array(8).keys()])) {
  const pad = el('button', 'pad keyed', `<span class="n"></span><kbd>${KEY_LABELS[p]}</kbd>`);
  pad.setAttribute('aria-label', `Pad ${p + 1}`);
  hold(pad, () => engine.padDown(p), () => engine.padUp(p));
  padEls[p] = pad;
  $('#pads').append(pad);
}

const buttonEls = KEY_LABELS.slice(16).map((label, i) => {
  const btn = el('button', 'btn keyed', `<span class="n"></span><kbd>${label}</kbd>`);
  btn.setAttribute('aria-label', `Button ${i + 1}`);
  hold(btn, () => engine.buttonDown(i), () => engine.buttonUp(i));
  $('#buttons').append(btn);
  return btn;
});

const presetEls = FACTORY_PRESETS.map((_, i) => {
  const btn = el('button', 'preset', String(i + 1));
  btn.addEventListener('click', (e) => (e.shiftKey ? savePreset(i) : recallPreset(i)));
  $('#presets').append(btn);
  return btn;
});

function recallPreset(i) {
  presetIndex = i;
  configure(Object.fromEntries(PRESET_FIELDS.map((k) => [k, presets[i][k]])));
  engine.lastEvent = `PRESET ${i + 1} · ${presets[i].name}`;
}

function savePreset(i) {
  presets[i] = { name: `User ${i + 1}`, ...Object.fromEntries(PRESET_FIELDS.map((k) => [k, engine.cfg[k]])) };
  presetIndex = i;
  persist();
  syncControls();
  engine.lastEvent = `SAVED to preset ${i + 1}`;
}

function renderKnobs() {
  knobEls.forEach((knob, i) => {
    const v = engine.knobs[i];
    knob.firstChild.style.setProperty('--angle', `${-135 + (v / 127) * 270}deg`);
    knob.firstChild.setAttribute('aria-valuenow', v);
    knob.children[1].textContent = v;
    knob.children[2].textContent = `CC ${engine.cfg.cc.knobBase + i}`;
  });
}

// ── settings panel ──────────────────────────────────────────────────────────
NOTE_NAMES.forEach((name, i) => $('#key').append(new Option(name, i)));
Object.keys(SCALES).forEach((name) => $('#scale').append(new Option(name, name)));

const bind = (id, key, parse = (v) => v) =>
  $(id).addEventListener('input', (e) => {
    const value = parse(e.target.value);
    if (typeof value === 'number' && Number.isNaN(value)) return;
    configure({ [key]: value });
  });
const int = (lo, hi) => (v) => Math.max(lo, Math.min(hi, parseInt(v, 10)));
bind('#channel', 'channel', int(1, 16));
bind('#mode', 'mode');
bind('#regions', 'regions', int(1, 12));
bind('#key', 'key', int(0, 11));
bind('#scale', 'scale');
bind('#octave', 'octave', int(0, 7));
bind('#twoHand', 'twoHand');
bind('#ceiling', 'ceiling', parseFloat);
bind('#buttonMode', 'buttonMode');
$('#synthOn').addEventListener('change', (e) => synth.setEnabled(e.target.checked));
$('#midiOut').addEventListener('change', (e) => midi.select(e.target.value));
$('#midiIn').addEventListener('change', (e) => midi.selectInput(e.target.value));
$('#resetCc').addEventListener('click', () => configure({ cc: DEFAULT_CC }));

const ccInputs = Object.fromEntries(CC_ROWS.map(([key, label]) => {
  const row = el('label', '', `${label} <input type="number" min="0" max="119" aria-label="${label} CC number">`);
  row.lastChild.addEventListener('change', (e) => {
    const v = int(0, 119)(e.target.value);
    if (!Number.isNaN(v)) configure({ cc: { [key]: v } });
  });
  $('#ccMap').append(row);
  return [key, row.lastChild];
}));

function syncControls() {
  const c = engine.cfg;
  for (const k of ['channel', 'mode', 'regions', 'key', 'scale', 'octave', 'twoHand', 'ceiling', 'buttonMode']) {
    const input = $(`#${k}`);
    if (document.activeElement !== input || input.type !== 'number') input.value = c[k];
  }
  $('#regionsOut').textContent = c.regions;
  $('#ceilingOut').textContent = `${Math.round(c.ceiling * 100)}%`;
  for (const [key, input] of Object.entries(ccInputs)) input.value = c.cc[key];
  padEls.forEach((pad, p) => {
    pad.firstChild.textContent = noteName(padNote(c, p));
  });
  buttonEls.forEach((btn, i) => {
    btn.firstChild.textContent = `CC ${c.cc.buttonBase + i}`;
  });
  presetEls.forEach((btn, i) => {
    btn.classList.toggle('on', i === presetIndex);
    btn.title = `${presets[i].name} — shift-click to save the current layout here`;
  });
  renderKnobs();
}

function renderMidi() {
  const select = $('#midiOut');
  select.replaceChildren(new Option('None (built-in synth only)', ''));
  for (const out of midi.outputs) select.append(new Option(out.name, out.name));
  if (midi.wanted && !midi.output) select.append(new Option(`${midi.wanted} (not connected)`, midi.wanted));
  select.value = midi.wanted;

  const selectIn = $('#midiIn');
  const active = midi.activeInputs.map((i) => i.name);
  const auto = midi.wantedIn === 'auto' && active.length ? ` → ${active.join(' + ')}` : '';
  selectIn.replaceChildren(new Option(`Auto (known controllers)${auto}`, 'auto'), new Option('None', ''));
  for (const input of midi.inputs) selectIn.append(new Option(input.name, input.name));
  if (midi.wantedIn && midi.wantedIn !== 'auto' && !active.length) {
    selectIn.append(new Option(`${midi.wantedIn} (not connected)`, midi.wantedIn));
  }
  selectIn.value = midi.wantedIn;

  const chip = $('#chipMidi');
  const links = [];
  if (active.length) links.push(`in ← ${active.join(' + ')}`);
  if (midi.output) links.push(`out → ${midi.output.name}`);
  chip.className = `chip ${links.length ? 'ok' : ''}`;
  if (!midi.supported) chip.textContent = 'midi · not supported in this browser';
  else if (midi.denied) chip.textContent = 'midi · permission denied';
  else if (links.length) chip.textContent = `midi · ${links.join(' · ')}`;
  else chip.textContent = `midi · ${midi.inputs.length} in / ${midi.outputs.length} out found`;
}

// ── keyboard ────────────────────────────────────────────────────────────────
const isTyping = (t) => t.tagName === 'SELECT' || (t.tagName === 'INPUT' && t.type === 'number');

addEventListener('keydown', (e) => {
  if (e.metaKey || e.ctrlKey || e.altKey || isTyping(e.target)) return;
  const i = KEY_CODES.indexOf(e.code);
  if (i >= 0) {
    e.preventDefault();
    if (e.repeat) return;
    synth.resume();
    engine.keyDown(i);
  } else if (/^Digit[1-6]$/.test(e.code)) {
    const n = Number(e.code.at(-1)) - 1;
    if (e.shiftKey) savePreset(n);
    else recallPreset(n);
  } else if (e.code === 'Escape') {
    engine.panic();
  }
});
addEventListener('keyup', (e) => {
  const i = KEY_CODES.indexOf(e.code);
  if (i >= 0) engine.keyUp(i);
});
const silence = () => {
  engine.releaseAll();
  handTracks.reset();
};
// Losing focus only drops held keys: hands keep playing while a DAW is in front.
addEventListener('blur', () => KEY_CODES.forEach((_, i) => engine.keyUp(i)));
document.addEventListener('visibilitychange', () => document.hidden && silence());

// ── camera ──────────────────────────────────────────────────────────────────
const stage = $('#stage');
const chip = (id, text, cls = '') => {
  $(id).textContent = text;
  $(id).className = `chip ${cls}`;
};

$('#start').addEventListener('click', async () => {
  synth.resume();
  const button = $('#start');
  if (tracker.running) {
    tracker.stopCamera();
    silence();
    chip('#chipCamera', 'camera · off');
    button.textContent = 'Start camera';
    return;
  }
  button.disabled = true;
  try {
    await tracker.startCamera();
    const { videoWidth: w, videoHeight: h } = tracker.video;
    if (w && h) $('.field').style.setProperty('--ar', w / h);
    chip('#chipCamera', `camera · ${w}×${h}`, 'ok');
    button.textContent = 'Stop camera';
    $('#hint').classList.add('hidden');
  } catch (err) {
    chip('#chipCamera', `camera · ${err.name === 'NotAllowedError' ? 'permission denied' : 'unavailable'}`, 'bad');
    $('#mouseHand').checked = true;
    $('#hint').firstElementChild.textContent = 'No camera — move the mouse over this area to play instead.';
  }
  button.disabled = false;
});

stage.addEventListener('pointermove', (e) => {
  const r = stage.getBoundingClientRect();
  mouse = { x: (e.clientX - r.left) / r.width, h: 1 - (e.clientY - r.top) / r.height };
});
stage.addEventListener('pointerleave', () => (mouse = null));
stage.addEventListener('pointerdown', () => synth.resume());

// ── drawing ─────────────────────────────────────────────────────────────────
const overlay = $('#overlay');
const leds = $('#leds');
const g = overlay.getContext('2d');
const lg = leds.getContext('2d');
const hue = (i, n) => (165 + (i * 300) / n) % 360;
const BONES = [[0, 1, 2, 3, 4], [0, 5, 6, 7, 8], [5, 9, 10, 11, 12], [9, 13, 14, 15, 16], [13, 17, 18, 19, 20], [0, 17]];

function fit(canvas) {
  const dpr = devicePixelRatio || 1;
  const w = Math.round(canvas.clientWidth * dpr);
  const h = Math.round(canvas.clientHeight * dpr);
  if (canvas.width !== w || canvas.height !== h) Object.assign(canvas, { width: w, height: h });
  return [canvas.clientWidth, canvas.clientHeight, dpr];
}

function drawStage(tracks) {
  const [W, H, dpr] = fit(overlay);
  const c = engine.cfg;
  const n = c.regions;
  const top = (1 - c.ceiling) * H;
  const active = engine.activeRegions();
  g.setTransform(dpr, 0, 0, dpr, 0, 0);
  g.clearRect(0, 0, W, H);
  g.textAlign = 'center';

  for (let i = 0; i < n; i++) {
    const x = (i / n) * W;
    const on = active.has(i);
    g.fillStyle = `hsla(${hue(i, n)}, 85%, 58%, ${on ? 0.42 : 0.1})`;
    g.fillRect(x, top, W / n, H - top);
    g.fillStyle = `hsla(${hue(i, n)}, 85%, ${on ? 92 : 72}%, ${on ? 1 : 0.85})`;
    g.font = `600 ${Math.max(11, Math.min(22, (W / n) * 0.3))}px ui-sans-serif, system-ui`;
    g.fillText(regionLabel(c, i), x + W / n / 2, H - 14);
    if (i) {
      g.fillStyle = 'rgba(255,255,255,0.16)';
      g.fillRect(x, top, 1, H - top);
    }
  }
  g.setLineDash([6, 6]);
  g.strokeStyle = 'rgba(255,255,255,0.5)';
  g.lineWidth = 1;
  g.beginPath();
  g.moveTo(0, top);
  g.lineTo(W, top);
  g.stroke();
  g.setLineDash([]);
  g.font = '11px ui-sans-serif, system-ui';
  g.textAlign = 'left';
  g.fillStyle = 'rgba(255,255,255,0.6)';
  g.fillText('▲ above this line: out of the field (silent)', 10, Math.max(12, top - 7));

  for (const tr of tracks) {
    const hand = engine.hands.get(tr.id);
    if (!hand) continue;
    const color = hand.role === 'sculpt' ? '#ff9f5a' : hand.inField ? '#5ee6c4' : '#9aa3ad';
    if (tr.extra) {
      g.strokeStyle = color;
      g.globalAlpha = 0.55;
      g.lineWidth = 2;
      for (const bone of BONES) {
        g.beginPath();
        bone.forEach((j, k) => g[k ? 'lineTo' : 'moveTo'](tr.extra[j][0] * W, tr.extra[j][1] * H));
        g.stroke();
      }
      g.globalAlpha = 1;
    }
    const x = tr.x * W;
    const y = (1 - tr.h) * H;
    g.beginPath();
    g.arc(x, y, hand.inField || hand.role === 'sculpt' ? 16 : 10, 0, Math.PI * 2);
    g.fillStyle = `${color}55`;
    g.fill();
    g.lineWidth = 2;
    g.strokeStyle = color;
    g.stroke();
    g.fillStyle = '#fff';
    g.font = '600 11px ui-sans-serif, system-ui';
    g.textAlign = 'center';
    g.fillText(hand.role === 'sculpt' ? 'SCULPT' : hand.inField ? 'PLAY' : '', x, y - 24);
  }
}

function drawLeds() {
  const [W, H, dpr] = fit(leds);
  const c = engine.cfg;
  const active = engine.activeRegions();
  const step = W / LED_COUNT;
  lg.setTransform(dpr, 0, 0, dpr, 0, 0);
  lg.clearRect(0, 0, W, H);
  for (let j = 0; j < LED_COUNT; j++) {
    const cx = (j + 0.5) / LED_COUNT;
    const region = Math.min(c.regions - 1, Math.floor(cx * c.regions));
    let light = active.has(region) ? 30 : 11;
    let sat = 80;
    for (const hand of engine.hands.values()) {
      const glow = Math.exp(-(((cx - hand.x) / 0.022) ** 2));
      const reach = hand.role === 'sculpt' ? 0.8 : hand.inField ? 0.5 + 0.5 * (1 - hand.h / c.ceiling) : 0.2;
      light += glow * reach * 60;
      if (hand.role === 'sculpt') sat -= glow * 70;
    }
    lg.fillStyle = `hsl(${hue(region, c.regions)}, ${Math.max(0, sat)}%, ${Math.min(88, light)}%)`;
    lg.beginPath();
    lg.roundRect(j * step + step * 0.18, H * 0.28, step * 0.64, H * 0.44, 2);
    lg.fill();
  }
}

let oledText = '';
function drawOled() {
  const c = engine.cfg;
  const val = (num) => String(engine.ccState.get(num) ?? 0).padStart(3, ' ');
  const text = `<b>${presetIndex + 1} · ${presets[presetIndex].name}</b>`
    + `${NOTE_NAMES[c.key]} ${c.scale} · oct ${c.octave} · ${c.regions} ${c.mode}<br>`
    + `press ${val(c.cc.press)}  pulse ${val(c.cc.pulse)}  sway ${val(c.cc.sway)}<br>`
    + `<span class="ev">${engine.lastEvent || 'ready'}</span>`;
  if (text !== oledText) $('#oled').innerHTML = oledText = text;
}

// ── main loop ───────────────────────────────────────────────────────────────
let trackerFailed = false;
function frame(now) {
  requestAnimationFrame(frame);
  let points = [];
  try {
    points = tracker.detect(now);
  } catch (err) {
    if (!trackerFailed) console.error(err);
    trackerFailed = true;
    chip('#chipTracker', 'tracker · error (see console)', 'bad');
  }
  if ($('#mouseHand').checked && mouse) points = [...points, mouse];
  const tracks = handTracks.update(points, now);
  engine.update(tracks, now);
  drawStage(tracks);
  drawLeds();
  drawOled();
  padEls.forEach((pad, p) => pad.classList.toggle('on', engine.padNotes.has(p)));
  buttonEls.forEach((btn, i) => btn.classList.toggle('on', engine.buttons[i]));
}

syncControls();
renderMidi();
requestAnimationFrame(frame);
midi.init().then(renderMidi);
tracker.load().then(
  () => chip('#chipTracker', `tracker · ready (${tracker.delegate})`, 'ok'),
  (err) => {
    console.error(err);
    chip('#chipTracker', 'tracker · failed to load', 'bad');
  },
);

window.drift = { engine, handTracks, synth, midi, tracker }; // handy in the console
