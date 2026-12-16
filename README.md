# Drift

A webcam + keyboard gesture MIDI controller, modelled on how the Audima Labs Sway works:
your hand's left-right position and height over a row of regions plays notes, chords and
modulation. MediaPipe hand tracking stands in for the infrared sensor bar, and
`Q W E R` `U I O P` (upper row) and `A S D F` `J K L ;` (lower row) stand in for the
16 hardware pads.

Not affiliated with or endorsed by Audima Labs.

## Run

```sh
npm start          # → http://localhost:5173
```

Open it in Chrome or Edge (Web MIDI), press **Start camera**, allow the camera. A built-in
synth plays straight away; no DAW needed. `npm test` runs the gesture-engine tests.

Everything (MediaPipe runtime and hand model) is in `vendor/`, so video never leaves the
machine and it works offline.

## Playing

The picture is mirrored. The coloured columns are the regions; the dashed line is the top
of the sensing field.

| Gesture | What you do | MIDI |
| --- | --- | --- |
| Strike | Drop a hand into the field. Faster = louder | Note on, velocity from speed |
| Glide | Slide sideways into the next region | New note on, then old note off (legato) |
| Press | Lower the hand toward the bottom | CC 36 |
| Pulse | Raise the hand while holding a note | CC 35 |
| Sway | Move left-right inside a region | CC 37 |
| Sculpt | Bring in a second hand | CC 16 (X), CC 17 (height) |
| Release | Lift above the dashed line, or take the hand away | Note off |

The playing hand also sends its full-surface position on CC 50 (X) and CC 38 (height).
In **Modulation only** mode each region sends a trigger CC on entry (73, 75, …) and a
follow CC with height (74, 76, …) instead of notes.

## Keys

| Key | Action |
| --- | --- |
| `Q W E R U I O P` | Upper row of pads (9–16) |
| `A S D F J K L ;` | Lower row of pads (1–8) |
| `Space` | Move the lower keys onto the 8 mappable buttons, and back |
| `1`–`6` | Recall a preset (`Shift` + number saves the current layout) |
| `Esc` | All notes off |

Pads play scale notes an octave below the regions. Buttons send CC 102–109 (toggle or
momentary). The eight knobs send CC 20–27: drag, scroll, or use arrow keys; double-click
centres one. Pads, buttons and presets can be clicked too.

With the built-in synth, Press opens the filter, Pulse adds vibrato, Sway pans, the
sculpt hand sets delay amount and resonance, and knobs 1–4 are volume, attack, release
and delay time.

## Sending MIDI to a DAW (macOS)

Browsers can't create a virtual MIDI port, so use the system loopback:

1. Open **Audio MIDI Setup** → Window → Show MIDI Studio → double-click **IAC Driver**.
2. Tick **Device is online** (a bus called "Bus 1" appears).
3. Reload Drift and pick **IAC Driver Bus 1** under *MIDI out*.
4. In the DAW, enable that bus as a MIDI input. Turn off *Built-in synth* if you don't want both.

Every CC number is editable under *CC map*, and settings persist in the browser.

## How close is it to the hardware?

Matches what is publicly documented: regions (1–12) holding notes, chords or modulation;
in-key note mapping; 16 pads, 8 buttons, 8 knobs, 6 preset buttons; channel 1; knobs on
CC 20–27; Pulse/Press/Sway on CC 35/36/37; X/Y on CC 50/38; mod-region pairs from CC 73.

My interpretation, because the exact behaviour isn't published: how each gesture is
detected, the button CCs (102–109), the second-hand CCs (16/17), and the pad notes.
Not included: MPE, per-region note/mod mixing, the 36-preset bank system, firmware-level
features of the companion app.

## Layout

- `src/engine.js` — gesture → MIDI logic (pure, tested in `test/`)
- `src/theory.js` — scales, chords, note names
- `src/tracker.js` — camera + MediaPipe Hand Landmarker
- `src/synth.js`, `src/midi.js` — built-in synth and Web MIDI output
- `src/main.js`, `index.html`, `style.css` — interface
