// Web MIDI output. Browsers cannot create virtual ports, so on macOS the usual
// route into a DAW is an IAC Driver bus (see README).

export class MidiOut {
  constructor(onChange) {
    this.access = null;
    this.output = null;
    this.onChange = onChange;
    this.wanted = localStorage.getItem('drift.midiOut') ?? '';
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

  refresh() {
    this.output = this.outputs.find((o) => o.name === this.wanted) ?? null;
    this.onChange?.();
  }

  select(name) {
    this.wanted = name;
    localStorage.setItem('drift.midiOut', name);
    this.refresh();
  }

  send(bytes) {
    if (this.output?.state === 'connected') this.output.send(bytes);
  }
}
