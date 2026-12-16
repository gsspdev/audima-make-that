// Scale / chord maths: keeps every region and pad in key. Mirrors src/theory.js.
#pragma once

#include <algorithm>
#include <string>

namespace drift
{
struct Scale
{
    const char* name;
    int length;
    int intervals[12];
};

inline constexpr Scale kScales[] = {
    { "Major", 7, { 0, 2, 4, 5, 7, 9, 11 } },
    { "Minor", 7, { 0, 2, 3, 5, 7, 8, 10 } },
    { "Dorian", 7, { 0, 2, 3, 5, 7, 9, 10 } },
    { "Phrygian", 7, { 0, 1, 3, 5, 7, 8, 10 } },
    { "Lydian", 7, { 0, 2, 4, 6, 7, 9, 11 } },
    { "Mixolydian", 7, { 0, 2, 4, 5, 7, 9, 10 } },
    { "Harmonic Minor", 7, { 0, 2, 3, 5, 7, 8, 11 } },
    { "Major Pentatonic", 5, { 0, 2, 4, 7, 9 } },
    { "Minor Pentatonic", 5, { 0, 3, 5, 7, 10 } },
    { "Blues", 6, { 0, 3, 5, 6, 7, 10 } },
    { "Chromatic", 12, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
};
inline constexpr int kNumScales = (int) (sizeof (kScales) / sizeof (kScales[0]));

inline constexpr const char* kNoteNames[12] = {
    "C", "C\xe2\x99\xaf", "D", "E\xe2\x99\xad", "E", "F", "F\xe2\x99\xaf", "G", "A\xe2\x99\xad", "A", "B\xe2\x99\xad", "B"
};

enum class Mode { notes, chords, mod };

/** MIDI note for a scale degree (0 = root in `octave`; degrees keep climbing through octaves). */
inline int scaleNote (int key, int scale, int octave, int degree)
{
    const auto& s = kScales[std::clamp (scale, 0, kNumScales - 1)];
    int oct = degree >= 0 ? degree / s.length : -((-degree + s.length - 1) / s.length);
    int step = degree - oct * s.length;
    return std::clamp (12 * (octave + 1) + key + 12 * oct + s.intervals[step], 0, 127);
}

/** Notes played by region `i`: one scale note, or a triad stacked in scale thirds. Returns the count. */
inline int regionNotes (Mode mode, int key, int scale, int octave, int i, int out[3])
{
    if (mode == Mode::chords)
    {
        for (int d = 0; d < 3; ++d)
            out[d] = scaleNote (key, scale, octave, i + d * 2);
        return 3;
    }
    if (mode == Mode::notes)
    {
        out[0] = scaleNote (key, scale, octave, i);
        return 1;
    }
    return 0;
}

/** Pads run up the scale starting one octave below the regions. */
inline int padNote (int key, int scale, int octave, int pad) { return scaleNote (key, scale, octave - 1, pad); }

inline std::string noteName (int n) { return std::string (kNoteNames[n % 12]) + std::to_string (n / 12 - 1); }

inline std::string regionLabel (Mode mode, int key, int scale, int octave, int i)
{
    int n[3];
    if (mode == Mode::mod)
        return "M" + std::to_string (i + 1);
    regionNotes (mode, key, scale, octave, i, n);
    if (mode == Mode::notes)
        return noteName (n[0]);
    std::string root = kNoteNames[n[0] % 12];
    int a = n[1] - n[0], b = n[2] - n[0];
    if (a == 4 && b == 7) return root;
    if (a == 3 && b == 7) return root + "m";
    if (a == 3 && b == 6) return root + "\xc2\xb0";
    if (a == 4 && b == 8) return root + "+";
    if (a == 5 && b == 7) return root + "sus4";
    if (a == 2 && b == 7) return root + "sus2";
    return root + "\xc2\xb7";
}
} // namespace drift
