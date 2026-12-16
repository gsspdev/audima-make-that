// Hardware controllers -> actions on the instrument. Pure: bytes in, an action out.
// Mirrors src/midi-in.js and adds the pad-grid and Ableton Push (User mode) maps.
#pragma once

#include "Theory.h"

#include <cstdint>

namespace drift
{
struct Action
{
    enum Type
    {
        none,
        padDown,       // index = pad 0-15, value = velocity (or -1 for the default)
        padUp,         // index = pad
        regionDown,    // index = grid slot 0-31, value = velocity (region = slot % 8, row = slot / 8)
        regionUp,      // index = grid slot
        slotPressure,  // index = slot (0-15 pads, 16-47 region keys), value = 0-127
        allPressure,   // value = 0-127, applied to every held pad (channel pressure)
        knob,          // index = knob 0-7, value = 0-127
        knobDelta,     // index = knob 0-7, value = signed steps
        buttonToggle,  // index = button 0-7
        buttonSet,     // index = button 0-7, value = 0/1
        preset,        // index = preset 0-5
        octaveDelta,   // value = +1 / -1
        regionsDelta,  // value = +1 / -1
        sculptStrip,   // value = 0-127
        keyDown,       // index = computer key 0-23 (lower pads, upper pads, buttons)
        keyUp,
        panic,
    };
    Type type = none;
    int index = 0;
    int value = 0;
};

enum class Profile { padGrid, pushUser, miniLab3, launchControlXl3 };
// Names for the "MIDI in map" setting: how notes arriving from the host's track are read.
inline constexpr const char* kProfileNames[] = { "Pad grid (notes 36-99)", "Push User Mode", "Arturia MiniLab 3", "Launch Control XL 3" };

// ---- 8 x 8 pad grid, notes 36-99 from the bottom-left (Push's User-mode numbering) --------
//   row 8  92-99   presets 1-6 . . all-notes-off (99)
//   row 4-7 60-91  the regions as playable keys, one octave per row (row 5 = the set octave)
//   row 3  52-59   buttons 1-8 (toggle)
//   row 2  44-51   upper pads 9-16
//   row 1  36-43   lower pads 1-8
inline Action gridNote (int note, int velocity, bool on)
{
    if (note >= 36 && note <= 51)
        return on ? Action { Action::padDown, note - 36, velocity } : Action { Action::padUp, note - 36, 0 };
    if (note >= 52 && note <= 59)
        return on ? Action { Action::buttonToggle, note - 52, 0 } : Action {};
    if (note >= 60 && note <= 91)
        return on ? Action { Action::regionDown, note - 60, velocity } : Action { Action::regionUp, note - 60, 0 };
    if (note >= 92 && note <= 97)
        return on ? Action { Action::preset, note - 92, 0 } : Action {};
    if (note == 99 && on)
        return { Action::panic, 0, 0 };
    return {};
}

/** Slot for pad pressure: pads 0-15, region keys 16-47, or -1. */
inline int gridSlot (int note) { return note >= 36 && note <= 51 ? note - 36 : (note >= 60 && note <= 91 ? note - 60 + 16 : -1); }

/** Octave offset of a region-key row: the second row of keys plays the set octave. */
inline int gridOctaveShift (int slot) { return slot / 8 - 1; }

inline Action translateGrid (int type, int d1, int d2)
{
    if (type == 0x90 && d2 > 0) return gridNote (d1, d2, true);
    if (type == 0x80 || type == 0x90) return gridNote (d1, 0, false);
    if (type == 0xa0 && gridSlot (d1) >= 0) return { Action::slotPressure, gridSlot (d1), d2 };
    if (type == 0xd0) return { Action::allPressure, 0, d1 };
    return {};
}

// ---- Ableton Push 2 / 3 in User mode (Ableton's push-interface document) ------------------
// Pads: the grid above. Encoders 1-8: CC 71-78, relative two's complement. Buttons above the
// display: CC 102-109; below it: CC 20-27. Touch strip: pitch bend. Press = 127, release = 0.
inline Action translatePush (int type, int d1, int d2)
{
    if (type == 0xb0)
    {
        if (d1 >= 71 && d1 <= 78) return { Action::knobDelta, d1 - 71, d2 < 64 ? d2 : d2 - 128 };
        if (d2 == 0) return {};
        if (d1 >= 102 && d1 <= 109) return { Action::buttonToggle, d1 - 102, 0 };
        if (d1 >= 20 && d1 <= 25) return { Action::preset, d1 - 20, 0 };
        if (d1 == 55) return { Action::octaveDelta, 0, 1 };
        if (d1 == 54) return { Action::octaveDelta, 0, -1 };
        if (d1 == 45) return { Action::regionsDelta, 0, 1 };
        if (d1 == 44) return { Action::regionsDelta, 0, -1 };
        return {};
    }
    if (type == 0xe0) return { Action::sculptStrip, 0, d2 };
    if ((type == 0x90 || type == 0x80) && d1 < 36) return {}; // encoder / strip touch notes
    return translateGrid (type, d1, d2);
}

// ---- Arturia MiniLab 3 (note names in Arturia's convention, middle C = C3 = 60) -----------
inline Action translateMiniLab3 (int type, int channel, int d1, int d2)
{
    static constexpr int padForKey[25] = { // semitones above C2 (48); -1 = black key / unused
        0, -1, 1, -1, 2, 3, -1, 8, -1, 9, -1, 10, 11, -1, 4, -1, 5, 6, -1, 7, -1, 12, -1, 13, 14
    };
    static constexpr int knobCcs[8] = { 86, 87, 89, 90, 110, 111, 116, 117 };
    const bool key = d1 >= 48 && d1 <= 72 && padForKey[d1 - 48] >= 0;
    if (type == 0x90 && d2 > 0)
    {
        if (key) return { Action::padDown, padForKey[d1 - 48], d2 };
        if (d1 >= 36 && d1 <= 43) return { Action::buttonToggle, d1 - 36, 0 }; // pads C1 ... G1
    }
    else if ((type == 0x80 || type == 0x90) && key)
        return { Action::padUp, padForKey[d1 - 48], 0 };
    else if (type == 0xb0 && channel == 1)
        for (int i = 0; i < 8; ++i)
            if (knobCcs[i] == d1)
                return { Action::knob, i, d2 };
    return {};
}

// ---- Novation Launch Control XL 3, Default Mode (Custom Mode 16): all CCs on channel 16 ---
inline Action translateLcxl3 (int type, int channel, int d1, int d2)
{
    if (type != 0xb0 || channel != 16)
        return {};
    if (d1 >= 13 && d1 <= 20) return { Action::knob, d1 - 13, d2 };                       // top encoder row
    if (d1 >= 45 && d1 <= 52) return d2 > 0 ? Action { Action::padDown, d1 - 45, -1 } : Action { Action::padUp, d1 - 45, 0 };
    if (d1 >= 37 && d1 <= 44) return d2 > 0 ? Action { Action::padDown, d1 - 37 + 8, -1 } : Action { Action::padUp, d1 - 37 + 8, 0 };
    if (d1 >= 5 && d1 <= 12) return { Action::buttonSet, d1 - 5, d2 >= 64 ? 1 : 0 };      // faders as switches
    return {};
}

inline Action translate (Profile profile, const uint8_t* bytes, int size)
{
    if (size < 2)
        return {};
    const int type = bytes[0] & 0xf0, channel = (bytes[0] & 0x0f) + 1;
    const int d1 = bytes[1], d2 = size > 2 ? bytes[2] : 0;
    switch (profile)
    {
        case Profile::pushUser: return translatePush (type, d1, d2);
        case Profile::miniLab3: return translateMiniLab3 (type, channel, d1, d2);
        case Profile::launchControlXl3: return translateLcxl3 (type, channel, d1, d2);
        case Profile::padGrid: break;
    }
    return translateGrid (type, d1, d2);
}

// ---- Push LED feedback (User mode) --------------------------------------------------------
// Only the palette entries Ableton documents as defaults are used.
namespace pushColour
{
    constexpr uint8_t off = 0, white = 122, lightGrey = 123, darkGrey = 124, blue = 125, green = 126, red = 127;
}

struct SurfaceState
{
    uint32_t padsDown = 0;       // bit per pad 0-15
    uint32_t keysDown = 0;       // bit per region-key slot 0-31
    uint32_t activeRegions = 0;  // regions held by a hand
    bool buttons[8] = {};
    int regions = 8;
    int preset = 0;
    Mode mode = Mode::notes;
};

struct PushLeds
{
    uint8_t pads[64] = {};   // index = note - 36
    uint8_t upper[8] = {};   // CC 102-109
    uint8_t lower[8] = {};   // CC 20-27
    bool operator== (const PushLeds& o) const
    {
        for (int i = 0; i < 64; ++i) if (pads[i] != o.pads[i]) return false;
        for (int i = 0; i < 8; ++i) if (upper[i] != o.upper[i] || lower[i] != o.lower[i]) return false;
        return true;
    }
};

inline PushLeds pushLedFrame (const SurfaceState& s)
{
    using namespace pushColour;
    PushLeds f;
    for (int p = 0; p < 16; ++p)
        f.pads[p] = (s.padsDown >> p) & 1 ? white : blue;
    for (int b = 0; b < 8; ++b)
    {
        f.pads[16 + b] = s.buttons[b] ? green : darkGrey;
        f.upper[b] = s.buttons[b] ? green : darkGrey;
    }
    for (int slot = 0; slot < 32; ++slot)
    {
        const int region = slot % 8;
        if (region >= s.regions || s.mode == Mode::mod)
            continue;
        const bool lit = ((s.keysDown >> slot) & 1) || ((s.activeRegions >> region) & 1 && gridOctaveShift (slot) == 0);
        f.pads[24 + slot] = lit ? white : (gridOctaveShift (slot) == 0 ? lightGrey : darkGrey);
    }
    for (int p = 0; p < 6; ++p)
    {
        f.pads[56 + p] = p == s.preset ? green : darkGrey;
        f.lower[p] = p == s.preset ? white : darkGrey;
    }
    f.pads[63] = red; // all notes off
    return f;
}
} // namespace drift
