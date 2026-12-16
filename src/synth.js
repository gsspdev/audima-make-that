// Small built-in polysynth so the controller makes sound without a DAW.
// It listens to the same MIDI bytes that go to the MIDI output.

const expo = (v, lo, hi) => lo * (hi / lo) ** v;

export class Synth {
  constructor() {
    this.ctx = null;
    this.enabled = true;
    this.voices = new Map();
    this.attack = 0.008;
    this.release = 0.35;
  }

  /** Must be called from a user gesture (browsers block audio until then). */
  resume() {
    if (!this.ctx) this.build();
    if (this.ctx.state !== 'running') this.ctx.resume();
  }

  build() {
    const ctx = (this.ctx = new AudioContext({ latencyHint: 'interactive' }));
    this.master = new GainNode(ctx, { gain: 0.5 });
    const comp = new DynamicsCompressorNode(ctx, { threshold: -14, ratio: 6 });
    this.filter = new BiquadFilterNode(ctx, { type: 'lowpass', frequency: 2400, Q: 3 });
    this.pan = new StereoPannerNode(ctx, { pan: 0 });
    this.delay = new DelayNode(ctx, { delayTime: 0.33, maxDelayTime: 1 });
    this.delaySend = new GainNode(ctx, { gain: 0.18 });
    const feedback = new GainNode(ctx, { gain: 0.38 });
    this.filter.connect(this.pan).connect(this.master).connect(comp).connect(ctx.destination);
    this.pan.connect(this.delaySend).connect(this.delay).connect(this.master);
    this.delay.connect(feedback).connect(this.delay);
    // Vibrato: one LFO shared by every voice, depth driven by Pulse.
    this.lfo = new OscillatorNode(ctx, { frequency: 5.6 });
    this.vibrato = new GainNode(ctx, { gain: 0 });
    this.lfo.connect(this.vibrato);
    this.lfo.start();
  }

  midi(bytes, cc) {
    if (!this.ctx) return;
    const [status, d1, d2] = bytes;
    const type = status & 0xf0;
    if (type === 0x90 && d2 > 0) this.noteOn(d1, d2);
    else if (type === 0x80 || type === 0x90) this.noteOff(d1);
    else if (type === 0xb0) this.control(d1, d2 / 127, cc);
  }

  noteOn(note, vel) {
    if (!this.enabled) return;
    this.noteOff(note, 0.02);
    const ctx = this.ctx;
    const t = ctx.currentTime;
    const freq = 440 * 2 ** ((note - 69) / 12);
    const amp = new GainNode(ctx, { gain: 0 });
    const level = 0.05 + 0.3 * (vel / 127) ** 1.6;
    amp.gain.setValueAtTime(0, t);
    amp.gain.linearRampToValueAtTime(level, t + this.attack);
    amp.gain.setTargetAtTime(level * 0.7, t + this.attack, 0.25);
    const oscs = [
      new OscillatorNode(ctx, { type: 'sawtooth', frequency: freq, detune: -6 }),
      new OscillatorNode(ctx, { type: 'sawtooth', frequency: freq, detune: 7 }),
      new OscillatorNode(ctx, { type: 'triangle', frequency: freq / 2 }),
    ];
    for (const o of oscs) {
      this.vibrato.connect(o.detune);
      o.connect(amp);
      o.start(t);
    }
    amp.connect(this.filter);
    this.voices.set(note, { amp, oscs });
  }

  noteOff(note, release = this.release) {
    const v = this.voices.get(note);
    if (!v) return;
    this.voices.delete(note);
    const t = this.ctx.currentTime;
    v.amp.gain.cancelScheduledValues(t);
    v.amp.gain.setTargetAtTime(0, t, release / 4);
    for (const o of v.oscs) o.stop(t + release * 1.5 + 0.05);
    setTimeout(() => v.amp.disconnect(), (release * 1.5 + 0.2) * 1000);
  }

  control(num, v, cc) {
    const t = this.ctx.currentTime;
    const set = (param, value, tc = 0.03) => param.setTargetAtTime(value, t, tc);
    if (num === 123) return this.allOff();
    if (num === cc.press) set(this.filter.frequency, expo(v, 220, 9000));
    else if (num === cc.pulse) set(this.vibrato.gain, v * 45);
    else if (num === cc.sway) set(this.pan.pan, (v - 0.5) * 1.2);
    else if (num === cc.sculptX) set(this.delaySend.gain, v * 0.7);
    else if (num === cc.sculptY) set(this.filter.Q, 0.5 + v * 16);
    else if (num === cc.knobBase) set(this.master.gain, v);
    else if (num === cc.knobBase + 1) this.attack = expo(v, 0.003, 0.5);
    else if (num === cc.knobBase + 2) this.release = expo(v, 0.05, 3);
    else if (num === cc.knobBase + 3) set(this.delay.delayTime, 0.05 + v * 0.7, 0.1);
  }

  allOff() {
    for (const note of [...this.voices.keys()]) this.noteOff(note, 0.05);
  }

  setEnabled(on) {
    this.enabled = on;
    if (!on && this.ctx) this.allOff();
  }
}
