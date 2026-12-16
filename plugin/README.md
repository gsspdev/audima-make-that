# Drift plug-in (VST3 + Audio Unit)

Drift as an instrument plug-in for macOS: the same gesture engine as the web app, a built-in
synth, MIDI output (standard or MPE), webcam hand tracking, and a ready-made layout for
Ableton Push 2 and Push 3.

**Use the VST3 in Ableton Live.** Live passes MIDI out of VST plug-ins but not out of Audio
Units, so the Audio Unit makes sound in Live but cannot send its notes to other tracks.

- [Install](#install)
- [Set up in Live 12](#set-up-in-live-12)
- [Webcam tracking](#webcam-tracking)
- [Push 2 and Push 3](#push-2-and-push-3)
- [Sending MIDI and MPE to other tracks](#sending-midi-and-mpe-to-other-tracks)
- [Other controllers and MIDI input](#other-controllers-and-midi-input)
- [Troubleshooting](#troubleshooting)
- [Building and testing](#building-and-testing)
- [What has and hasn't been tested](#what-has-and-hasnt-been-tested)

## Install

You need a Mac running macOS 11 or later, Xcode (or its command line tools:
`xcode-select --install`) and CMake (`brew install cmake`). From the repository folder:

```sh
scripts/install-plugin.sh
```

This builds the plug-in if needed, copies it to your user plug-in folders, and checks the
Audio Unit with Apple's validator:

```
~/Library/Audio/Plug-Ins/VST3/Drift.vst3
~/Library/Audio/Plug-Ins/Components/Drift.component
```

No administrator password is needed. `scripts/uninstall-plugin.sh` removes both.

JUCE is used from `/Applications/JUCE` if it is there (or `JUCE_PATH=/path/to/JUCE`);
otherwise the build downloads JUCE 8.0.8 from GitHub. To build for both Apple silicon and
Intel, run `UNIVERSAL=1 scripts/build-plugin.sh` before installing.

## Set up in Live 12

1. **Settings › Plug-Ins**: turn on **Use VST3 Plug-In System Folders**, then press **Rescan**.
   (Hold Option while clicking Rescan to force a full rescan if Drift does not appear.)
2. In the browser, open **Plug-Ins › VST3 › Drift** and drag **Drift** onto a MIDI track.
3. Click the wrench on the device to open Drift's window.
4. Drag in the playing field with the mouse to check that it makes sound, then start a tracker.

## Webcam tracking

There are two trackers. Use either; if both run, the browser tracker wins.

### Start camera (inside the plug-in)

Press **Start camera** in Drift's window. The first time, macOS asks whether *Ableton Live*
may use the camera — allow it. The picture appears behind the regions, and tracking keeps
running when Drift's window is closed. This tracker uses Apple's built-in hand detection.

If you ever denied the request: **System Settings › Privacy & Security › Camera**, switch on
Ableton Live, and restart Live.

### Open browser tracker (MediaPipe)

Press **Open browser tracker**. A page opens in your browser at `http://127.0.0.1:47800/`,
served by the plug-in itself. Press **Start camera** on that page and allow the camera.

- Use Chrome or Edge. They keep tracking while the tab is behind Live; other browsers only
  track while the page is visible.
- Leave the tab open while you play. Closing it stops tracking.
- **Demo motion** on that page sends a fake hand across the regions, to test the connection
  without a camera.
- The page and the plug-in only talk to each other on your own computer. No video or hand
  data leaves it.

Each Drift instance serves its own page. A second instance uses port 47801, and so on; the
address is shown at the bottom right of Drift's window.

### Playing

The gestures are the same as the web app (see the main README): drop a hand in to strike,
slide sideways to glide, lower it to press, raise it to pulse, move within a region to sway,
bring in a second hand to sculpt, lift out to release. You can also drag in the playing
field with the mouse.

## Push 2 and Push 3

Push works with Drift in two ways at once. Neither needs any mapping work.

### 1. Device view: the encoders

Select Drift's track and press **Device** on Push. Drift has 40 parameters, few enough that
Live shows them all automatically, eight per page, in this order:

| Page | Encoders 1–8 |
| --- | --- |
| 1 Layout | Mode · Regions · Key · Scale · Octave · 2nd Hand · Ceiling · Preset |
| 2 Knobs | Knob 1–8 (each sends CC 20–27) |
| 3 Buttons | Button 1–8 (each sends CC 102–109) |
| 4 Output | MIDI Out (Standard/MPE) · Channel · Sway Bend · Btn Mode · Pad Vel · Controller · Ctrl Link · Synth On |
| 5 Synth | Volume · Attack · Release · Cutoff · Resonance · Delay Mix · Delay Time · Press>Filter |

Everything here can be automated and MIDI-mapped in Live like any other device.

### 2. User mode: the pads and buttons

Drift connects to Push's **User Port** by itself (shown as "Linked: …" at the bottom right of
its window). Press **User** on Push and the pads light up with Drift's layout. Press **User**
again to go back to Live. No setting in Live is needed, and Live keeps control of Push the
rest of the time.

```
 row 8   presets 1 2 3 4 5 6   ·   all notes off (top-right pad, red)
 row 7   ┐
 row 6   │ the regions as playable keys, one octave per row
 row 5   │ (row 5 is the octave you set; row 4 is one below)
 row 4   ┘
 row 3   buttons 1–8 (toggle; green = on)
 row 2   upper pads 9–16
 row 1   lower pads 1–8
```

| Push control | Drift |
| --- | --- |
| Encoders 1–8 | Knobs 1–8 |
| 8 buttons above the display | Toggle buttons 1–8 |
| First 6 buttons below the display | Presets 1–6 |
| Octave Up / Down | Octave |
| Left / Right arrows | Fewer / more regions |
| Touch strip | Second-hand height (CC 17) |
| Pad pressure | Aftertouch on held pads |

The region keys follow the current mode, so in Chords mode each pad plays a chord.

Notes for Push 3:

- Use it connected to the computer (Control Mode). In standalone mode Push cannot run
  third-party plug-ins.
- Before pressing User, set the pads' pressure to **Poly** or **Mono** aftertouch rather
  than MPE. In MPE mode Push changes MIDI channel on every press.

Do not also enable **Track** for "Ableton Push … (User Port)" under Live's **Settings ›
Link, Tempo & MIDI**. Drift already reads that port, and every pad would trigger twice.

To stop Drift connecting to controllers, turn **Controller link** off.

## Sending MIDI and MPE to other tracks

Drift outputs every note and control change it generates (VST3 only):

1. Create a second MIDI track with the instrument you want to play.
2. Set its **MIDI From** to Drift's track, and the chooser below it to **Drift**.
3. Set its **Monitor** to **In**.
4. Turn off **Built-in synth** in Drift if you only want the other instrument.

Standard output sends notes plus Press (CC 36), Pulse (CC 35), Sway (CC 37), hand X / height
(CC 50 / 38), second hand (CC 16 / 17), knobs (CC 20–27), buttons (CC 102–109) and, in Mod
mode, a trigger and a follow CC per region (from CC 73).

**MPE** (set *MIDI out* to MPE): every note gets its own channel (2–16), with Press as
channel pressure, Pulse as timbre (CC 74) and, if you raise **Sway bend**, Sway as pitch
bend. With *Second hand* set to Play, each hand shapes its own notes independently. To pass
MPE on in Live, right-click Drift's title bar and enable **MPE Mode**, and use an
MPE-capable instrument on the receiving track. The built-in synth always follows each note
individually.

## Other controllers and MIDI input

Notes that reach Drift through its track are treated as controller input, not played
directly. *MIDI in map* chooses how they are read:

| MIDI in map | Notes |
| --- | --- |
| Pad grid (default) | 36–51 pads 1–16 · 52–59 toggle buttons 1–8 · 60–91 region keys · 92–97 presets · 99 all notes off |
| Push User Mode | The same grid (only needed if you route the User Port through Live yourself) |
| Arturia MiniLab 3 | White keys C2–C4 → pads, pads C1–G1 → toggle buttons (as in the web app) |
| Launch Control XL 3 | Used by the Audio Unit only; see below |

A VST3 cannot receive control changes from Live's track, so Drift reads knobs and faders
straight from the controllers it recognises: the **MiniLab 3**'s knobs and all of the
**Launch Control XL 3** (Default Mode 16: top encoders → knobs, buttons → pads, faders →
toggle buttons). For the MiniLab's keys, arm Drift's track as usual and set *MIDI in map* to
Arturia MiniLab 3.

With Drift's window focused, the computer keys work as in the web app (`QWER UIOP`,
`ASDF JKL;`, `ZXCV NM,.`, `1`–`6`, `Esc`). Live takes letter keys for itself while its
Computer MIDI Keyboard is on (toggle it with `M`).

## Troubleshooting

| Problem | Try |
| --- | --- |
| Drift is not in Live's browser | Settings › Plug-Ins: enable the VST3 system folders, then Option-click Rescan. Run `scripts/install-plugin.sh` again and read its output. |
| Push's encoders show nothing in Device view | Click the triangle on the device in Live to unfold its parameters. If the panel is empty, click **Configure** and touch the controls you want. |
| Start camera does nothing / "camera blocked" | System Settings › Privacy & Security › Camera: enable Ableton Live, restart Live. Or use the browser tracker. |
| Browser tracker button is greyed out | Another program is using ports 47800–47823, or the plug-in was copied without its `Resources` folder. Reinstall with the script. |
| Tracker page says "plug-in · not connected" | The Drift instance that opened it was removed. Press Open browser tracker again. |
| Pads trigger twice from Push | Turn off Track for the Push User Port in Live's MIDI settings. |
| Push pads stay dark or flicker in User mode | Check "Linked:" lists the Push User Port and *Controller link* is on. With several Drift instances, leave *Controller link* on in only one. |
| No MIDI on the second track | Use the VST3, not the Audio Unit. Check MIDI From shows **Drift** in the lower chooser and Monitor is In. |

## Building and testing

```sh
scripts/build-plugin.sh        # configure, build, run the tests
```

- `plugin/build/drift_tests` — the engine, MPE output, controller maps, Push LED layout,
  synth and network helpers (no JUCE needed).
- `plugin/build/drift_host_test_artefacts/Release/drift_host_test <Drift.vst3>` — loads the
  built plug-in the way a DAW does and checks MIDI in, MIDI out, audio, the parameter count
  and state save/restore. Add `serve 60` to keep it running and print the MIDI it sends,
  which is how the browser tracker was tested without a DAW.
- `cmake --build plugin/build --target drift_ui_snapshot` builds a tool that renders the
  editor to a PNG.

Source layout:

- `Source/Engine.h`, `Theory.h` — gestures → MIDI (a C++ port of `src/engine.js`, plus MPE)
- `Source/Synth.h` — the built-in synth
- `Source/Controllers.h`, `ControllerLinks.h` — controller maps, Push link and LEDs
- `Source/CameraTracker.mm` — built-in camera tracking (AVFoundation + Vision)
- `Source/HandLink.cpp`, `tracker/` — the local server and the MediaPipe browser tracker
- `Source/PluginProcessor.cpp`, `PluginEditor.cpp` — the plug-in and its window

JUCE is dual-licensed (AGPLv3 or a commercial licence). That matters if you distribute the
built plug-in to other people.

## What has and hasn't been tested

Tested on the machine it was built on (macOS 13, Apple silicon):

- Both plug-ins build; the Audio Unit passes Apple's `auval`.
- The VST3 loads in a test host: instrument, MIDI in and out, 41 parameters (40 + bypass),
  pad note → MIDI out, knob parameter → CC out, audio, state save/restore.
- Browser tracker → plug-in → MIDI out, end to end, with MediaPipe running in Chrome and a
  simulated hand.
- Direct link to a connected Arturia MiniLab 3.

Not tested, because it needs things that could not be driven automatically:

- Inside Ableton Live itself (scanning, the device panel, routing MIDI between tracks).
- A real hand in front of a real camera, for either tracker.
- The browser tracker while its tab is actually hidden behind another window.
- A Push 2 or Push 3. The layout follows Ableton's published Push 2 interface document;
  Ableton does not publish one for Push 3, which is reported to use the same numbering.
  Only the seven LED colours that document lists as defaults are used.
- A Launch Control XL 3, and Intel Macs.

Not included: Windows and Linux builds, an editable CC map, and saving your own presets
inside the plug-in (use Live's device presets).
