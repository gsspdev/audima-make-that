// Gesture -> MIDI engine. A C++ port of src/engine.js with MPE output added.
// Pure standard C++ (no JUCE) so it can be unit-tested and run on the audio thread:
// nothing here allocates after construction.
//
// Coordinates: x is 0..1 left->right as the player sees the mirrored picture,
// h ("height") is 0..1 with 0 at the bottom of the frame and 1 at the top.
// A hand is "in the field" while it is below cfg.ceiling.
#pragma once

#include "Theory.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace drift
{
struct MidiMsg
{
    uint8_t status = 0, d1 = 0, d2 = 0, size = 3;
};

struct CcMap
{
    int press = 36;        // nearness to the bottom of the field
    int pulse = 35;        // how far the hand has risen since the strike
    int sway = 37;         // left-right position inside the current region
    int x = 50;            // full-surface X of the playing hand
    int y = 38;            // full-surface height of the playing hand
    int sculptX = 16;      // second hand X
    int sculptY = 17;      // second hand height
    int knobBase = 20;     // knobs 1-8 -> CC 20-27
    int buttonBase = 102;  // buttons 1-8 -> CC 102-109
    int regionBase = 73;   // mod regions: trigger CC 73, 75, ... / follow CC 74, 76, ...
};

enum class TwoHand { sculpt, play };
enum class Output { standard, mpe };

struct Config
{
    int channel = 1; // standard output only; MPE always uses the lower zone (manager = channel 1)
    int key = 11;    // B
    int scale = 1;   // index into kScales (minor)
    int octave = 3;
    int regions = 8;
    Mode mode = Mode::notes;
    TwoHand twoHand = TwoHand::sculpt;
    float ceiling = 0.8f;
    bool buttonToggle = true;
    int padVelocity = 100;
    Output output = Output::standard;
    float swayBend = 0.0f; // MPE: semitones of pitch bend at the edge of a region (0 = off)
    int bendRange = 48;    // MPE: pitch-bend range announced to the receiver
    CcMap cc;
};

inline float clampf (float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline int to7 (float v) { return (int) std::lround (clampf (v, 0.0f, 1.0f) * 127.0f); }

/** Strike velocity from hand speed (frame-widths per second). */
inline int strikeVelocity (float speed)
{
    return (int) std::lround (clampf (36.0f + ((speed - 0.15f) / 2.35f) * 91.0f, 36.0f, 127.0f));
}

struct Point
{
    float x = 0, h = 0;
};

constexpr int kMaxHands = 4;

struct Track
{
    int id = 0;
    float x = 0, h = 0, rawX = 0, rawH = 0, vx = 0, vh = 0;
    double born = 0, seen = 0;
    int frames = 0;
};

/** Gives raw detections stable ids, smooths them and estimates velocity.
    A hand that drops out for less than graceMs keeps its id (and its notes). */
class HandTracks
{
public:
    float graceMs = 160, posTau = 40, velTau = 60, maxJump = 0.4f;
    Track tracks[kMaxHands];
    int count = 0;

    void update (const Point* points, int n, double t)
    {
        n = std::min (n, kMaxHands);
        struct Pair { float d; int ti, pi; };
        Pair pairs[kMaxHands * kMaxHands];
        int np = 0;
        for (int ti = 0; ti < count; ++ti)
            for (int pi = 0; pi < n; ++pi)
                pairs[np++] = { std::hypot (points[pi].x - tracks[ti].rawX, points[pi].h - tracks[ti].rawH), ti, pi };
        std::sort (pairs, pairs + np, [] (const Pair& a, const Pair& b) { return a.d < b.d; });

        bool usedT[kMaxHands] = {}, usedP[kMaxHands] = {};
        for (int k = 0; k < np; ++k)
        {
            const auto& pr = pairs[k];
            if (pr.d > maxJump || usedT[pr.ti] || usedP[pr.pi])
                continue;
            usedT[pr.ti] = usedP[pr.pi] = true;
            auto& tr = tracks[pr.ti];
            const auto& p = points[pr.pi];
            const double dt = t - tr.seen;
            if (dt > 0)
            {
                const float a = 1.0f - (float) std::exp (-dt / posTau);
                const float b = 1.0f - (float) std::exp (-dt / velTau);
                tr.vx += b * ((float) ((p.x - tr.rawX) / dt * 1000.0) - tr.vx);
                tr.vh += b * ((float) ((p.h - tr.rawH) / dt * 1000.0) - tr.vh);
                tr.x += a * (p.x - tr.x);
                tr.h += a * (p.h - tr.h);
                tr.frames++;
            }
            tr.rawX = p.x;
            tr.rawH = p.h;
            tr.seen = t;
        }
        int w = 0;
        for (int ti = 0; ti < count; ++ti)
            if (usedT[ti] || t - tracks[ti].seen <= graceMs)
                tracks[w++] = tracks[ti];
        count = w;
        for (int pi = 0; pi < n && count < kMaxHands; ++pi)
        {
            if (usedP[pi])
                continue;
            Track tr;
            tr.id = nextId++;
            tr.x = tr.rawX = points[pi].x;
            tr.h = tr.rawH = points[pi].h;
            tr.born = tr.seen = t;
            tr.frames = 1;
            tracks[count++] = tr;
        }
    }

    void reset() { count = 0; }

private:
    int nextId = 1;
};

enum class Role { none, play, sculpt };

struct Hand
{
    bool used = false;
    int id = 0;
    double born = 0;
    Role role = Role::none;
    bool inField = false;
    int region = -1;
    int notes[3] = {}, chans[3] = {}, numNotes = 0;
    float strikeH = 0;
    double strikeT = 0;
    float x = 0, h = 0, vx = 0, vh = 0;
    int frames = 0;
};

class Engine
{
public:
    static constexpr int kPadSlots = 16;        // pads 1-16
    static constexpr int kRegionKeySlots = 32;  // regions played from pads (controller grid)
    static constexpr int kSlots = kPadSlots + kRegionKeySlots;

    Config cfg;
    std::vector<MidiMsg> out; // drained by the caller after every call
    Hand hands[kMaxHands];
    int knobs[8];
    bool buttons[8] = {};
    char lastEvent[96] = "ready";

    Engine()
    {
        out.reserve (4096);
        for (auto& k : knobs) k = 64;
        clearSendState();
    }

    // ---- configuration -------------------------------------------------------------------
    void setConfig (const Config& c)
    {
        const bool musical = c.channel != cfg.channel || c.key != cfg.key || c.scale != cfg.scale
                             || c.octave != cfg.octave || c.regions != cfg.regions || c.mode != cfg.mode
                             || c.twoHand != cfg.twoHand || c.output != cfg.output;
        const bool rewire = c.channel != cfg.channel || c.output != cfg.output;
        if (musical)
            releaseAll();
        if (rewire)
        {
            if (c.output != cfg.output && cfg.output == Output::mpe)
                sendZoneConfig (0); // leaving MPE: close the zone
            clearSendState();
        }
        const bool toMpe = c.output == Output::mpe && (cfg.output != Output::mpe || c.bendRange != cfg.bendRange);
        cfg = c;
        if (toMpe)
            announceMpe();
    }

    bool mpe() const { return cfg.output == Output::mpe; }
    int globalCh() const { return mpe() ? 0 : std::clamp (cfg.channel, 1, 16) - 1; }

    /** MPE Configuration Message for the lower zone (15 member channels) and its bend range.
        Call again whenever the receiver may have been reset (e.g. playback start). */
    void announceMpe()
    {
        if (! mpe())
            return;
        sendZoneConfig (15);
        emit3 (0xb1, 101, 0); // RPN 0 (pitch-bend sensitivity) on a member channel = whole zone
        emit3 (0xb1, 100, 0);
        emit3 (0xb1, 6, (uint8_t) cfg.bendRange);
        emit3 (0xb1, 38, 0);
    }

    // ---- hands ---------------------------------------------------------------------------
    void update (const Track* tracks, int n, double t)
    {
        for (auto& hand : hands)
        {
            if (! hand.used)
                continue;
            bool live = false;
            for (int i = 0; i < n; ++i)
                live = live || tracks[i].id == hand.id;
            if (! live)
            {
                if (hand.inField)
                    exitField (hand);
                hand = Hand();
            }
        }
        for (int i = 0; i < n; ++i)
        {
            Hand* hand = findHand (tracks[i].id);
            if (hand == nullptr)
            {
                for (auto& slot : hands)
                    if (! slot.used) { hand = &slot; break; }
                if (hand == nullptr)
                    continue;
                *hand = Hand();
                hand->used = true;
                hand->id = tracks[i].id;
                hand->born = t;
            }
            hand->x = tracks[i].x;
            hand->h = tracks[i].h;
            hand->vx = tracks[i].vx;
            hand->vh = tracks[i].vh;
            hand->frames = tracks[i].frames;
        }
        assignRoles();
        for (auto& hand : hands)
        {
            if (! hand.used)
                continue;
            if (hand.role == Role::play)
                stepPlay (hand, t);
            else
                stepSculpt (hand);
        }
        if (mpe()) // every playing hand shapes its own notes
            for (auto& hand : hands)
                if (hand.used && hand.role == Role::play && hand.inField)
                    expressNotes (hand, exprFor (hand));
        if (Hand* lead = leadHand())
            expressGlobal (*lead);
    }

    /** The playing hand that struck most recently drives the zone-wide expression CCs. */
    Hand* leadHand()
    {
        Hand* lead = nullptr;
        for (auto& h : hands)
            if (h.used && h.role == Role::play && h.inField && (lead == nullptr || h.strikeT > lead->strikeT))
                lead = &h;
        return lead;
    }

    uint32_t activeRegions() const
    {
        uint32_t mask = 0;
        for (const auto& h : hands)
            if (h.used && h.inField && h.region >= 0)
                mask |= 1u << h.region;
        return mask;
    }

    // ---- pads, region keys, buttons, knobs ------------------------------------------------
    void padDown (int p, int velocity = -1)
    {
        if (p < 0 || p >= kPadSlots || slots[p].n > 0)
            return;
        const int n = padNote (cfg.key, cfg.scale, cfg.octave, p);
        slots[p].n = 1;
        slots[p].notes[0] = n;
        slots[p].chans[0] = startNote (n, velocity < 0 ? cfg.padVelocity : velocity, nullptr);
        std::snprintf (lastEvent, sizeof (lastEvent), "PAD %d \xc2\xb7 %s", p + 1, noteName (n).c_str());
    }

    void padUp (int p) { slotUp (p); }

    /** Play a region from a pad grid: `slot` identifies the pad, `octaveShift` its row. */
    void regionKeyDown (int slot, int region, int octaveShift, int velocity)
    {
        const int s = kPadSlots + slot;
        if (slot < 0 || slot >= kRegionKeySlots || slots[s].n > 0 || region < 0 || region >= cfg.regions)
            return;
        int notes[3];
        const int count = regionNotes (cfg.mode, cfg.key, cfg.scale, cfg.octave + octaveShift, region, notes);
        for (int i = 0; i < count; ++i)
        {
            slots[s].notes[i] = notes[i];
            slots[s].chans[i] = startNote (notes[i], velocity, nullptr);
        }
        slots[s].n = count;
        if (count > 0)
            std::snprintf (lastEvent, sizeof (lastEvent), "KEY %s \xc2\xb7 vel %d",
                           regionLabel (cfg.mode, cfg.key, cfg.scale, cfg.octave + octaveShift, region).c_str(), velocity);
    }

    void regionKeyUp (int slot) { slotUp (kPadSlots + slot); }

    /** Pad pressure: channel pressure per note in MPE, polyphonic aftertouch otherwise.
        Slots 0-15 are the pads, 16-47 the region keys. */
    void slotPressure (int s, int value)
    {
        if (s < 0 || s >= kSlots)
            return;
        for (int i = 0; i < slots[s].n; ++i)
        {
            if (mpe())
                pressure (slots[s].chans[i], value);
            else
                emit3 ((uint8_t) (0xa0 | slots[s].chans[i]), (uint8_t) slots[s].notes[i], (uint8_t) std::clamp (value, 0, 127));
        }
    }

    /** Channel pressure from a pad controller: applied to every held pad and region key. */
    void allSlotsPressure (int value)
    {
        for (int s = 0; s < kSlots; ++s)
            slotPressure (s, value);
    }

    uint32_t keysDown() const
    {
        uint32_t mask = 0;
        for (int k = 0; k < kRegionKeySlots; ++k)
            if (slots[kPadSlots + k].n > 0)
                mask |= 1u << k;
        return mask;
    }

    uint32_t padsDown() const
    {
        uint32_t mask = 0;
        for (int p = 0; p < kPadSlots; ++p)
            if (slots[p].n > 0)
                mask |= 1u << p;
        return mask;
    }

    /** Computer keys. 0-7: lower pads, 8-15: upper pads, 16-23: buttons. */
    void keyDown (int i)
    {
        if (i < 0 || i >= 24 || heldKeys[i])
            return;
        heldKeys[i] = true;
        if (i < 16) padDown (i); else buttonDown (i - 16);
    }

    void keyUp (int i)
    {
        if (i < 0 || i >= 24 || ! heldKeys[i])
            return;
        heldKeys[i] = false;
        if (i < 16) padUp (i); else buttonUp (i - 16);
    }

    void buttonDown (int i) { setButton (i, cfg.buttonToggle ? ! buttons[i] : true); }
    void buttonUp (int i)
    {
        if (! cfg.buttonToggle)
            setButton (i, false);
    }
    void buttonToggle (int i) { setButton (i, ! buttons[i]); }
    void buttonSet (int i, bool on)
    {
        if (i >= 0 && i < 8 && buttons[i] != on)
            setButton (i, on);
    }

    void setKnob (int i, int v)
    {
        if (i < 0 || i >= 8)
            return;
        knobs[i] = std::clamp (v, 0, 127);
        cc (globalCh(), cfg.cc.knobBase + i, knobs[i]);
        std::snprintf (lastEvent, sizeof (lastEvent), "KNOB %d \xc2\xb7 CC %d = %d", i + 1, cfg.cc.knobBase + i, knobs[i]);
    }

    /** Second-hand height from something other than a hand (e.g. a touch strip). */
    void sculptStrip (int value) { cc (globalCh(), cfg.cc.sculptY, value); }

    int ccValue (int num) const
    {
        const int v = ccState[globalCh()][num & 127];
        return v < 0 ? 0 : v;
    }

    // ---- release -------------------------------------------------------------------------
    /** Stop every sounding note and forget hand state (hands re-strike on the next frame). */
    void releaseAll()
    {
        for (int ch = 0; ch < 16; ++ch)
            for (int n = 0; n < 128; ++n)
                if (noteCounts[ch][n] > 0)
                {
                    noteCounts[ch][n] = 0;
                    emit3 ((uint8_t) (0x80 | ch), (uint8_t) n, 0);
                }
        std::memset (chanNotes, 0, sizeof (chanNotes));
        for (auto& s : slots)
            s.n = 0;
        std::memset (heldKeys, 0, sizeof (heldKeys));
        for (auto& hand : hands)
        {
            if (hand.used && hand.inField && cfg.mode == Mode::mod && hand.region >= 0)
                cc (globalCh(), cfg.cc.regionBase + 2 * hand.region, 0);
            hand.inField = false;
            hand.region = -1;
            hand.numNotes = 0;
            hand.role = Role::none;
        }
    }

    void panic()
    {
        releaseAll();
        for (int ch = 0; ch < (mpe() ? 16 : 1); ++ch)
            emit3 ((uint8_t) (0xb0 | (mpe() ? ch : globalCh())), 123, 0);
        std::snprintf (lastEvent, sizeof (lastEvent), "PANIC \xc2\xb7 all notes off");
    }

private:
    struct Slot
    {
        int n = 0, notes[3] = {}, chans[3] = {};
    };
    struct Expr
    {
        int press = 0, pulse = 0, sway = 64, bend = 8192;
    };

    Slot slots[kSlots];
    bool heldKeys[24] = {};
    uint8_t noteCounts[16][128] = {};
    int chanNotes[16] = {};
    int16_t ccState[16][128];
    int16_t pressState[16], bendState[16];
    int lastMember = 0;

    void clearSendState()
    {
        std::memset (ccState, 0xff, sizeof (ccState));
        std::memset (pressState, 0xff, sizeof (pressState));
        std::memset (bendState, 0xff, sizeof (bendState));
    }

    void emit3 (uint8_t status, uint8_t d1, uint8_t d2, uint8_t size = 3)
    {
        if (out.size() < out.capacity())
            out.push_back ({ status, d1, d2, size });
    }

    void sendZoneConfig (int members)
    {
        emit3 (0xb0, 101, 0); // RPN 6 on the manager channel = MPE Configuration Message
        emit3 (0xb0, 100, 6);
        emit3 (0xb0, 6, (uint8_t) members);
    }

    // ---- low-level MIDI ------------------------------------------------------------------
    void noteOn (int ch, int n, int vel)
    {
        noteCounts[ch][n]++;
        chanNotes[ch]++;
        emit3 ((uint8_t) (0x90 | ch), (uint8_t) n, (uint8_t) std::clamp (vel, 1, 127));
    }

    void noteOff (int ch, int n)
    {
        if (noteCounts[ch][n] == 0)
            return;
        chanNotes[ch] = std::max (0, chanNotes[ch] - 1);
        if (--noteCounts[ch][n] == 0)
            emit3 ((uint8_t) (0x80 | ch), (uint8_t) n, 0);
    }

    void cc (int ch, int num, int val)
    {
        val = std::clamp (val, 0, 127);
        num &= 127;
        if (ccState[ch][num] == val)
            return;
        ccState[ch][num] = (int16_t) val;
        emit3 ((uint8_t) (0xb0 | ch), (uint8_t) num, (uint8_t) val);
    }

    void pressure (int ch, int val)
    {
        val = std::clamp (val, 0, 127);
        if (pressState[ch] == val)
            return;
        pressState[ch] = (int16_t) val;
        emit3 ((uint8_t) (0xd0 | ch), (uint8_t) val, 0, 2);
    }

    void bend (int ch, int value14)
    {
        value14 = std::clamp (value14, 0, 16383);
        if (bendState[ch] == value14)
            return;
        bendState[ch] = (int16_t) value14;
        emit3 ((uint8_t) (0xe0 | ch), (uint8_t) (value14 & 127), (uint8_t) (value14 >> 7));
    }

    /** MPE: the member channel (2-16) carrying the fewest notes, rotating on ties. */
    int allocChannel()
    {
        if (! mpe())
            return globalCh();
        int best = -1;
        for (int k = 1; k <= 15; ++k)
        {
            const int ch = 1 + (lastMember + k - 1) % 15;
            if (best < 0 || chanNotes[ch] < chanNotes[best])
                best = ch;
        }
        lastMember = best;
        return best;
    }

    /** Note on. In MPE the note gets its own channel, primed with its expression first. */
    int startNote (int n, int vel, const Expr* e)
    {
        const int ch = allocChannel();
        if (mpe())
        {
            bend (ch, e != nullptr ? e->bend : 8192);
            cc (ch, 74, e != nullptr ? e->pulse : 0);
            pressure (ch, e != nullptr ? e->press : 0);
        }
        noteOn (ch, n, vel);
        return ch;
    }

    void slotUp (int s)
    {
        if (s < 0 || s >= kSlots)
            return;
        for (int i = 0; i < slots[s].n; ++i)
            noteOff (slots[s].chans[i], slots[s].notes[i]);
        slots[s].n = 0;
    }

    // ---- gestures ------------------------------------------------------------------------
    Hand* findHand (int id)
    {
        for (auto& h : hands)
            if (h.used && h.id == id)
                return &h;
        return nullptr;
    }

    void assignRoles()
    {
        if (cfg.twoHand == TwoHand::play)
        {
            for (auto& h : hands)
                if (h.used)
                    h.role = Role::play;
            return;
        }
        Hand* player = nullptr;
        for (auto& h : hands)
            if (h.used && h.role == Role::play)
                player = &h;
        if (player == nullptr)
            for (auto& h : hands)
                if (h.used && (player == nullptr || h.born < player->born || (h.born == player->born && h.id < player->id)))
                    player = &h;
        for (auto& h : hands)
            if (h.used)
                h.role = &h == player ? Role::play : Role::sculpt;
    }

    float regionPos (const Hand& hand) const { return clampf (hand.x, 0.0f, 0.9999f) * (float) cfg.regions; }

    Expr exprFor (const Hand& hand) const
    {
        Expr e;
        const float y = hand.h / cfg.ceiling;
        const float span = cfg.ceiling - hand.strikeH;
        const float sway = clampf (regionPos (hand) - (float) hand.region, 0.0f, 1.0f);
        e.press = to7 (1.0f - y);
        e.pulse = span > 0.05f ? to7 ((hand.h - hand.strikeH) / span) : 0;
        e.sway = to7 (sway);
        e.bend = 8192 + (int) std::lround ((sway - 0.5f) * 2.0f * cfg.swayBend / (float) std::max (1, cfg.bendRange) * 8191.0f);
        return e;
    }

    void stepPlay (Hand& hand, double t)
    {
        const bool wasIn = hand.inField;
        const bool inNow = hand.frames >= 2 && hand.h < cfg.ceiling + (wasIn ? 0.02f : -0.02f);
        if (! inNow)
        {
            if (wasIn)
                exitField (hand);
            return;
        }
        const float pos = regionPos (hand);
        int r = (int) std::floor (pos);
        if (wasIn && r != hand.region)
        {
            // Hysteresis: must travel a little past the boundary before the region changes.
            const float edge = (float) (r > hand.region ? hand.region + 1 : hand.region);
            if (std::fabs (pos - edge) < 0.12f)
                r = hand.region;
        }
        if (! wasIn)
        {
            hand.inField = true;
            enterRegion (hand, r, strikeVelocity (std::hypot (hand.vx, hand.vh)), t, "STRIKE");
        }
        else if (r != hand.region)
        {
            enterRegion (hand, r, strikeVelocity (std::fabs (hand.vx) * 1.5f), t, "GLIDE");
        }
        hand.strikeH = std::min (hand.strikeH, hand.h);
    }

    void enterRegion (Hand& hand, int r, int vel, double t, const char* gesture)
    {
        int oldNotes[3], oldChans[3];
        const int oldCount = hand.numNotes, oldRegion = hand.region;
        std::memcpy (oldNotes, hand.notes, sizeof (oldNotes));
        std::memcpy (oldChans, hand.chans, sizeof (oldChans));

        hand.region = r;
        hand.strikeH = hand.h;
        hand.strikeT = t;
        const Expr e = exprFor (hand);
        hand.numNotes = regionNotes (cfg.mode, cfg.key, cfg.scale, cfg.octave, r, hand.notes);
        for (int i = 0; i < hand.numNotes; ++i)
            hand.chans[i] = startNote (hand.notes[i], vel, &e);
        for (int i = 0; i < oldCount; ++i) // new note first -> legato glide
            noteOff (oldChans[i], oldNotes[i]);
        if (cfg.mode == Mode::mod)
        {
            if (oldRegion >= 0)
                cc (globalCh(), cfg.cc.regionBase + 2 * oldRegion, 0);
            cc (globalCh(), cfg.cc.regionBase + 2 * r, 127);
            std::snprintf (lastEvent, sizeof (lastEvent), "%s region %d", gesture, r + 1);
        }
        else
        {
            std::snprintf (lastEvent, sizeof (lastEvent), "%s %s \xc2\xb7 vel %d", gesture,
                           regionLabel (cfg.mode, cfg.key, cfg.scale, cfg.octave, r).c_str(), vel);
        }
    }

    void exitField (Hand& hand)
    {
        const bool wasLead = leadHand() == &hand;
        for (int i = 0; i < hand.numNotes; ++i)
            noteOff (hand.chans[i], hand.notes[i]);
        if (cfg.mode == Mode::mod && hand.region >= 0)
            cc (globalCh(), cfg.cc.regionBase + 2 * hand.region, 0);
        hand.inField = false;
        hand.region = -1;
        hand.numNotes = 0;
        if (wasLead && leadHand() == nullptr)
        {
            cc (globalCh(), cfg.cc.pulse, 0);
            cc (globalCh(), cfg.cc.sway, 64);
        }
    }

    void expressNotes (Hand& hand, const Expr& e)
    {
        for (int i = 0; i < hand.numNotes; ++i)
        {
            pressure (hand.chans[i], e.press);
            cc (hand.chans[i], 74, e.pulse);
            bend (hand.chans[i], e.bend);
        }
    }

    void expressGlobal (Hand& hand)
    {
        const Expr e = exprFor (hand);
        const int ch = globalCh();
        const int y = to7 (hand.h / cfg.ceiling);
        cc (ch, cfg.cc.press, e.press);
        cc (ch, cfg.cc.pulse, e.pulse);
        cc (ch, cfg.cc.sway, e.sway);
        cc (ch, cfg.cc.x, to7 (hand.x));
        cc (ch, cfg.cc.y, y);
        if (cfg.mode == Mode::mod)
            cc (ch, cfg.cc.regionBase + 2 * hand.region + 1, y);
    }

    void stepSculpt (Hand& hand)
    {
        if (hand.frames < 2)
            return;
        cc (globalCh(), cfg.cc.sculptX, to7 (hand.x));
        cc (globalCh(), cfg.cc.sculptY, to7 (hand.h));
    }

    void setButton (int i, bool on)
    {
        if (i < 0 || i >= 8)
            return;
        buttons[i] = on;
        cc (globalCh(), cfg.cc.buttonBase + i, on ? 127 : 0);
        std::snprintf (lastEvent, sizeof (lastEvent), "BUTTON %d %s \xc2\xb7 CC %d", i + 1, on ? "on" : "off", cfg.cc.buttonBase + i);
    }
};
} // namespace drift
