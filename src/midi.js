// Web MIDI: one output (to a DAW or synth) and controller input.
// Browsers cannot create virtual ports, so on macOS the usual route into a DAW
// is an IAC Driver bus (see README).

export class MidiPorts {
  /**
   * @param {() => void} onChange           ports appeared, vanished or were reselected
   * @param {(bytes: Uint8Array) => void} onMessage  a message arrived on an input
   * @param {(portName: string) => boolean} isAuto   ports listened to when the input is "auto"
   */
  constructor(onChange, onMessage, isAuto) {
    Object.assign(this, { onChange, onMessage, isAuto });
    this.access = null;
    this.output = null;
    this.activeInputs = [];
    this.wanted = localStorage.getItem('drift.midiOut') ?? '';
    this.wantedIn = localStorage.getItem('drift.midiIn') ?? 'auto';
    this.supported = 'requestMIDIAccess' in navigator;
  }

  async init() {
    if (!this.supported) return false;
    try {
      this.access = await navigator.requestMIDIAccess({ sysex: false });
    } catch {
      this.denied = true;
      return false;
    }
    this.access.onstatechange = () => this.refresh();
    this.refresh();
    return true;
  }

  get outputs() {
    return this.access ? [...this.access.outputs.values()] : [];
  }

  get inputs() {
    return this.access ? [...this.access.inputs.values()] : [];
  }

  refresh() {
    this.output = this.outputs.find((o) => o.name === this.wanted) ?? null;
    // "auto" listens to every recognised controller at once.
    const active = this.inputs.filter((i) =>
      i.state === 'connected' && (this.wantedIn === 'auto' ? this.isAuto(i.name) : i.name === this.wantedIn));
    for (const input of this.inputs) {
      input.onmidimessage = active.includes(input) ? (e) => this.onMessage(e.data) : null;
    }
    this.activeInputs = active;
    this.onChange?.();
  }

  select(name) {
    this.wanted = name;
    localStorage.setItem('drift.midiOut', name);
    this.refresh();
  }

  selectInput(name) {
    this.wantedIn = name;
    localStorage.setItem('drift.midiIn', name);
    this.refresh();
  }

  send(bytes) {
    if (this.output?.state === 'connected') this.output.send(bytes);
  }
}
