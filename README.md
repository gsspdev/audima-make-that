# Drift

A webcam + keyboard gesture MIDI controller, modelled on how the Audima Labs Sway works:
your hand's left-right position and height over a row of regions plays notes, chords and
modulation. MediaPipe hand tracking stands in for the infrared sensor bar, and
three keyboard rows stand in for the hardware: `Q W E R` `U I O P` and `A S D F` `J K L ;`
for the 16 pads, `Z X C V` `N M , .` for the 8 buttons.

Not affiliated with or endorsed by Audima Labs.

## Run

```sh
npm start          # → http://localhost:5173
```

Open it in Chrome or Edge (Web MIDI), press **Start camera**, allow the camera. A built-in
synth plays straight away; no DAW needed. `npm test` runs the gesture-engine tests.

Everything (MediaPipe runtime and hand model) is in `vendor/`, so video never leaves the
machine and it works offline.

## Plug-in for Ableton Live (VST3 / Audio Unit)

Drift also builds as a macOS instrument plug-in with the same engine, a built-in synth, MIDI
and MPE output, webcam tracking inside the DAW, and a ready-made Ableton Push 2 / 3 layout.

```sh
scripts/install-plugin.sh      # builds, installs for your user, validates the Audio Unit
```

Then in Live 12: **Settings › Plug-Ins › Rescan**, and drag **Plug-Ins › VST3 › Drift** onto
a MIDI track. Press **Device** on Push for the parameters on the encoders, or **User** for
Drift's pad layout. Full instructions, the Push layout, MIDI routing and troubleshooting are
in [plugin/README.md](plugin/README.md).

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
| `Z X C V N M , .` | Buttons 1–8 |
| `1`–`6` | Select presets 1–6 (`Shift` + number saves the current layout) |
| `Esc` | All notes off |

Pads play scale notes an octave below the regions. Buttons send CC 102–109 (toggle or
momentary). The eight knobs send CC 20–27: drag, scroll, or use arrow keys; double-click
centres one. Pads, buttons and presets can be clicked too.

With the built-in synth, Press opens the filter, Pulse adds vibrato, Sway pans, the
sculpt hand sets delay amount and resonance, and knobs 1–4 are volume, attack, release
and delay time.

## Hardware controllers

Drift listens to any controller it recognises as soon as it is plugged in; several can
be used together. *Controller in* (under Output) shows what it found, and lets you pick a
port by hand or turn input off. The maps live in `src/midi-in.js`.

The browser only starts the built-in synth after a click or key press in the page, so
click once after loading before playing from hardware.

### Arturia MiniLab 3

Recognised by its "Minilab3 MIDI" port. Note names are Arturia's (middle C = C3):

| MiniLab 3 | Drift |
| --- | --- |
| White keys C2 D2 E2 F2 · G2 A2 B2 C3 | Left pads: 1–4 (lower) · 9–12 (upper) |
| White keys D3 E3 F3 G3 · A3 B3 C4 | Right pads: 5–8 (lower) · 13–15 (upper) |
| Knobs, channel 1 CC 86, 87, 89, 90, 110, 111, 116, 117 | Knobs 1–8 |
| Pads C1 C♯1 D1 D♯1 E1 F1 F♯1 G1 | Toggle buttons 1–8 |

Key velocity is passed through to the pad. D3–C4 is only seven white keys, so pad 16
has no key (it is still on `P`). Black keys are unused.

### Novation Launch Control XL 3

Drift uses the XL 3's built-in **Default Mode** (Custom Mode 16), so there is nothing to
set up in Novation Components. That mode cannot be edited and always sends the same
control changes on MIDI channel 16.

1. Connect the XL 3 over USB. It powers up in standalone mode, which is what Drift needs.
   Don't put it in DAW mode: that mode reports on the separate DAW port, which Drift ignores.
2. On the XL 3, press **Mode** and select Custom Mode **16**.
3. Reload Drift. *Controller in* should show the XL 3's main MIDI port (the one without
   "DAW" or "DIN" in its name).

| Launch Control XL 3 | Sends (channel 16) | Drift |
| --- | --- | --- |
| Encoders, top row | CC 13–20 | Knobs 1–8 |
| Buttons, upper row | CC 37–44 | Upper pads 9–16 |
| Buttons, lower row | CC 45–52 | Lower pads 1–8 |
| Faders 1–8 | CC 5–12 | Buttons 1–8: on above half-way, off below |
| Encoders, middle and bottom rows | CC 21–28, 29–36 | Unused |

Good to know:

- The XL 3 has 16 buttons and Drift has 16 pads plus 8 toggle buttons, so the faders act
  as the eight switches. Push a fader up to turn its button on, pull it down to turn it off.
- The encoders are endless and send absolute values (0–127), so Drift's knobs follow them
  directly. Turning a knob on screen does not update the XL 3's own position.
- XL 3 buttons carry no velocity; pads played from them use a fixed velocity of 100.
- A pad sounds while its button sends a value above 0 and stops at 0. If a pad stays on
  after you let go, the buttons are latching rather than momentary.
- Page, Track, Record, Play, Solo/Arm and Mute/Select are not used.

CC numbers are from Novation's [user guide appendix](https://userguides.novationmusic.com/hc/en-gb/articles/26260540230162-Launch-Control-XL-3-appendix)
and [programmer's reference guide](https://fael-downloads-prod.focusrite.com/customer/prod/downloads/launch_control_xl_3_programmer_s_reference_guide-pdf_en.pdf).
The appendix gives the ranges; which button row is 37–44 and the press/release values are
inferred from the numbering, so swap the two halves of `padCcs` in `src/midi-in.js` if the
rows come out upside down.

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
- `src/synth.js`, `src/midi.js` — built-in synth, Web MIDI output and controller input
- `src/midi-in.js` — hardware controller → pads / knobs / buttons map
- `src/main.js`, `index.html`, `style.css` — interface
- `plugin/` — the VST3 / Audio Unit plug-in (C++, JUCE); see [plugin/README.md](plugin/README.md)
- `scripts/` — build, install and uninstall the plug-in
