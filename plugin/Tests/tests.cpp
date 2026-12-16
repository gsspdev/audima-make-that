// Unit tests for the JUCE-free core (engine, controller maps, synth, WebSocket helpers).
// Build and run with scripts/build-plugin.sh, or directly:
//   clang++ -std=c++17 -I plugin/Source plugin/Tests/tests.cpp -o drift_tests && ./drift_tests
#include "Controllers.h"
#include "Engine.h"
#include "Synth.h"
#include "WebSocketUtil.h"

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using namespace drift;

static int failures = 0, checks = 0;
#define CHECK(cond) do { ++checks; if (! (cond)) { ++failures; std::printf ("    FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { ++checks; auto va = (a); auto vb = (b); if (! (va == vb)) { ++failures; std::printf ("    FAILED %s:%d  %s == %s  (%s vs %s)\n", __FILE__, __LINE__, #a, #b, std::to_string (va).c_str(), std::to_string (vb).c_str()); } } while (0)

static void test (const char* name, const std::function<void()>& body)
{
    const int before = failures;
    body();
    std::printf ("%s %s\n", failures == before ? "ok  " : "FAIL", name);
}

struct Rig
{
    Engine engine;
    HandTracks tracks;
    std::vector<MidiMsg> log;
    double t = 0;

    explicit Rig (const Config& c = Config()) { engine.setConfig (c); drain(); log.clear(); }

    void drain()
    {
        log.insert (log.end(), engine.out.begin(), engine.out.end());
        engine.out.clear();
    }
    void frame (std::vector<Point> points)
    {
        t += 33;
        tracks.update (points.data(), (int) points.size(), t);
        engine.update (tracks.tracks, tracks.count, t);
        drain();
    }
    void settle (std::vector<Point> points) { for (int i = 0; i < 12; ++i) frame (points); }

    /** Note-ons and note-offs as "on:ch:note" / "off:ch:note" joined by spaces. */
    std::string notes() const
    {
        std::string s;
        for (const auto& m : log)
        {
            const int type = m.status & 0xf0;
            if (type != 0x90 && type != 0x80) continue;
            if (! s.empty()) s += " ";
            s += (type == 0x90 ? "on:" : "off:") + std::to_string ((m.status & 15) + 1) + ":" + std::to_string (m.d1);
        }
        return s;
    }
    std::vector<int> ccs (int num, int ch = 1) const
    {
        std::vector<int> v;
        for (const auto& m : log)
            if ((m.status & 0xf0) == 0xb0 && (m.status & 15) == ch - 1 && m.d1 == num) v.push_back (m.d2);
        return v;
    }
    int last (int num, int ch = 1) const { auto v = ccs (num, ch); return v.empty() ? -1 : v.back(); }
    int count (int statusType) const
    {
        int n = 0;
        for (const auto& m : log) n += (m.status & 0xf0) == statusType ? 1 : 0;
        return n;
    }
    int firstVelocity() const
    {
        for (const auto& m : log) if ((m.status & 0xf0) == 0x90) return m.d2;
        return -1;
    }
};

static bool near (int a, int b, int tol) { return a >= b - tol && a <= b + tol; }

int main()
{
    test ("theory: B minor scale, chords and pads", [] {
        CHECK_EQ (scaleNote (11, 1, 3, 0), 59);
        CHECK_EQ (scaleNote (11, 1, 3, 7), 71);
        CHECK_EQ (scaleNote (11, 1, 3, -1), 57);
        int n[3];
        CHECK_EQ (regionNotes (Mode::chords, 11, 1, 3, 0, n), 3);
        CHECK (n[0] == 59 && n[1] == 62 && n[2] == 66);
        CHECK (regionLabel (Mode::chords, 11, 1, 3, 0) == "Bm");
        CHECK (regionLabel (Mode::chords, 11, 1, 3, 2) == "D");
        CHECK_EQ (padNote (11, 1, 3, 0), 47);
    });

    test ("strike: a hand entering the field plays the note of its region", [] {
        Rig r;
        r.settle ({ { 0.05f, 0.95f } });
        CHECK (r.notes().empty());
        r.settle ({ { 0.05f, 0.4f } });
        CHECK (r.notes() == "on:1:59");
    });

    test ("strike velocity grows with hand speed", [] {
        Rig slow, fast;
        slow.settle ({ { 0.05f, 0.95f } });
        for (float h = 0.95f; h > 0.5f; h -= 0.01f) slow.frame ({ { 0.05f, h } });
        fast.settle ({ { 0.05f, 0.95f } });
        for (float h = 0.95f; h > 0.3f; h -= 0.08f) fast.frame ({ { 0.05f, h } });
        CHECK (fast.firstVelocity() > slow.firstVelocity() + 20);
    });

    test ("glide is legato, and hovering on a boundary does not retrigger", [] {
        Rig r;
        r.settle ({ { 0.05f, 0.4f } });
        r.settle ({ { 0.2f, 0.4f } });
        CHECK (r.notes() == "on:1:59 on:1:61 off:1:59");
        Rig h;
        h.settle ({ { 0.1f, 0.4f } });
        for (int i = 0; i < 20; ++i) h.frame ({ { i % 2 ? 0.122f : 0.128f, 0.4f } });
        CHECK (h.notes() == "on:1:59");
    });

    test ("lifting out or vanishing releases the note and resets pulse/sway", [] {
        Rig r;
        r.settle ({ { 0.05f, 0.4f } });
        r.settle ({ { 0.05f, 0.95f } });
        CHECK (r.notes() == "on:1:59 off:1:59");
        CHECK_EQ (r.last (35), 0);
        CHECK_EQ (r.last (37), 64);
        Rig v;
        v.settle ({ { 0.05f, 0.4f } });
        v.frame ({}); // one dropped detection: still held
        CHECK (v.notes() == "on:1:59");
        v.settle ({});
        CHECK (v.notes() == "on:1:59 off:1:59");
    });

    test ("press, pulse and sway follow the hand", [] {
        Rig r;
        r.settle ({ { 0.0625f, 0.2f } });
        CHECK (near (r.last (36), 95, 2));
        CHECK (near (r.last (37), 64, 2));
        r.settle ({ { 0.0625f, 0.5f } });
        CHECK (near (r.last (35), 64, 3));
        CHECK (r.last (36) < 60);
        r.settle ({ { 0.11f, 0.5f } });
        CHECK (r.last (37) > 100);
        CHECK (r.notes() == "on:1:59");
    });

    test ("chords, mod regions and the configured channel", [] {
        Config c;
        c.mode = Mode::chords;
        c.channel = 5;
        Rig chords (c);
        chords.settle ({ { 0.05f, 0.4f } });
        CHECK (chords.notes() == "on:5:59 on:5:62 on:5:66");

        Config m;
        m.mode = Mode::mod;
        m.regions = 4;
        Rig mod (m);
        mod.settle ({ { 0.3f, 0.4f } });
        CHECK (mod.notes().empty());
        CHECK (mod.ccs (75) == std::vector<int> { 127 });
        CHECK (near (mod.last (76), 64, 2));
        mod.settle ({ { 0.3f, 0.95f } });
        CHECK (mod.ccs (75) == (std::vector<int> { 127, 0 }));
    });

    test ("second hand sculpts, or plays in two-hand mode", [] {
        Rig r;
        r.settle ({ { 0.05f, 0.4f } });
        r.settle ({ { 0.05f, 0.4f }, { 0.9f, 0.5f } });
        CHECK (r.notes() == "on:1:59");
        CHECK (near (r.last (16), 114, 2));
        CHECK (near (r.last (17), 64, 2));
        r.settle ({ { 0.9f, 0.5f } }); // the remaining hand takes over
        CHECK (r.notes() == "on:1:59 off:1:59 on:1:71");
        Config c;
        c.twoHand = TwoHand::play;
        Rig duo (c);
        duo.settle ({ { 0.05f, 0.4f }, { 0.9f, 0.4f } });
        CHECK (duo.count (0x90) == 2);
    });

    test ("pads, keys, buttons and knobs", [] {
        Rig r;
        r.engine.keyDown (0);
        r.engine.keyDown (0);
        r.engine.keyDown (8);
        r.engine.keyUp (0);
        r.engine.keyUp (8);
        r.engine.keyDown (16);
        r.engine.keyUp (16);
        r.engine.keyDown (16);
        r.engine.keyUp (16);
        r.engine.setKnob (7, 99);
        r.engine.buttonSet (2, true);
        r.engine.buttonSet (2, true);
        r.engine.padDown (1, 33);
        r.drain();
        CHECK (r.notes() == "on:1:47 on:1:61 off:1:47 off:1:61 on:1:49");
        CHECK (r.ccs (102) == (std::vector<int> { 127, 0 }));
        CHECK (r.ccs (27) == std::vector<int> { 99 });
        CHECK (r.ccs (104) == std::vector<int> { 127 });
        CHECK_EQ (r.log.back().d2, 33);
        CHECK_EQ ((int) r.engine.padsDown(), 2);
    });

    test ("changing key releases held notes", [] {
        Rig r;
        r.settle ({ { 0.05f, 0.4f } });
        Config c = r.engine.cfg;
        c.key = 0;
        r.engine.setConfig (c);
        r.settle ({ { 0.05f, 0.4f } });
        CHECK (r.notes() == "on:1:59 off:1:59 on:1:48");
    });

    test ("MPE: zone is announced, each note gets its own member channel", [] {
        Config c;
        c.output = Output::mpe;
        Engine e;
        e.setConfig (c);
        // MCM: RPN 6 = 15 on channel 1, then bend range 48 on channel 2.
        CHECK (e.out.size() == 7);
        CHECK (e.out[0].status == 0xb0 && e.out[1].d1 == 100 && e.out[1].d2 == 6 && e.out[2].d2 == 15);
        CHECK (e.out[3].status == 0xb1 && e.out[5].d1 == 6 && e.out[5].d2 == 48);

        c.mode = Mode::chords;
        Rig r (c);
        r.settle ({ { 0.05f, 0.4f } });
        CHECK (r.notes() == "on:2:59 on:3:62 on:4:66");
    });

    test ("MPE: pressure, timbre and bend are per note and precede the note-on", [] {
        Config c;
        c.output = Output::mpe;
        c.twoHand = TwoHand::play;
        c.swayBend = 2.0f;
        Rig r (c);
        r.settle ({ { 0.0625f, 0.2f }, { 0.8f, 0.6f } });
        CHECK (r.notes() == "on:2:59 on:3:69" || r.notes() == "on:2:69 on:3:59");
        // First message on a member channel is the bend, then CC74, pressure, and only then the note.
        std::vector<int> firstTypes;
        for (const auto& m : r.log)
            if ((m.status & 15) == 1) firstTypes.push_back (m.status & 0xf0);
        CHECK (firstTypes.size() >= 4 && firstTypes[0] == 0xe0 && firstTypes[1] == 0xb0 && firstTypes[2] == 0xd0 && firstTypes[3] == 0x90);
        // The two hands are at different heights, so their channel pressures differ.
        int p2 = -1, p3 = -1;
        for (const auto& m : r.log)
        {
            if (m.status == 0xd1) { p2 = m.d1; CHECK_EQ ((int) m.size, 2); }
            if (m.status == 0xd2) p3 = m.d1;
        }
        CHECK (p2 >= 0 && p3 >= 0 && std::abs (p2 - p3) > 30);
        CHECK (r.last (36, 1) >= 0); // zone-wide CCs still go out on the manager channel
        // Sway bends the note: moving right inside the region raises the bend above centre.
        r.log.clear();
        r.settle ({ { 0.11f, 0.2f }, { 0.8f, 0.6f } });
        int bend = -1;
        for (const auto& m : r.log)
            if ((m.status & 0xf0) == 0xe0) bend = (m.d2 << 7) | m.d1;
        CHECK (bend > 8192 + 100 && bend < 8192 + 400); // < 2 semitones of a 48-semitone range
        CHECK (r.count (0x90) == 0);
    });

    test ("MPE: pads get a clean channel; leaving MPE closes the zone", [] {
        Config c;
        c.output = Output::mpe;
        Rig r (c);
        r.engine.padDown (0);
        r.engine.slotPressure (0, 90);
        r.engine.padUp (0);
        r.drain();
        CHECK (r.notes() == "on:2:47 off:2:47");
        bool sawCentredBend = false, sawPressure = false;
        for (const auto& m : r.log)
        {
            sawCentredBend = sawCentredBend || (m.status == 0xe1 && m.d1 == 0 && m.d2 == 64);
            sawPressure = sawPressure || (m.status == 0xd1 && m.d1 == 90);
        }
        CHECK (sawCentredBend && sawPressure);
        r.log.clear();
        c.output = Output::standard;
        r.engine.setConfig (c);
        r.drain();
        CHECK (r.log.size() == 3 && r.log[2].d1 == 6 && r.log[2].d2 == 0);
        r.engine.padDown (0);
        r.engine.slotPressure (0, 50);
        r.drain();
        CHECK (r.log.back().status == 0xa0 && r.log.back().d1 == 47 && r.log.back().d2 == 50);
    });

    test ("region keys play the layout from a pad grid", [] {
        Config c;
        c.mode = Mode::chords;
        Rig r (c);
        r.engine.regionKeyDown (8, 0, gridOctaveShift (8), 90);   // second key row = set octave
        r.engine.regionKeyDown (1, 1, gridOctaveShift (1), 90);   // first key row = octave below
        r.engine.regionKeyDown (15, 9, 0, 90);                    // beyond the 8 regions: ignored
        r.engine.regionKeyUp (8);
        r.engine.regionKeyUp (1);
        r.drain();
        CHECK (r.notes() == "on:1:59 on:1:62 on:1:66 on:1:49 on:1:52 on:1:55 off:1:59 off:1:62 off:1:66 off:1:49 off:1:52 off:1:55");
    });

    test ("controller maps: pad grid and Push User mode", [] {
        auto tr = [] (Profile p, int a, int b, int c) { const uint8_t m[3] = { (uint8_t) a, (uint8_t) b, (uint8_t) c }; return translate (p, m, 3); };
        Action a = tr (Profile::padGrid, 0x90, 36, 90);
        CHECK (a.type == Action::padDown && a.index == 0 && a.value == 90);
        a = tr (Profile::padGrid, 0x80, 51, 0);
        CHECK (a.type == Action::padUp && a.index == 15);
        a = tr (Profile::padGrid, 0x90, 52, 100);
        CHECK (a.type == Action::buttonToggle && a.index == 0);
        CHECK (tr (Profile::padGrid, 0x80, 52, 0).type == Action::none);
        a = tr (Profile::padGrid, 0x90, 68, 80);
        CHECK (a.type == Action::regionDown && a.index == 8 && a.index % 8 == 0 && gridOctaveShift (a.index) == 0);
        a = tr (Profile::padGrid, 0x90, 97, 80);
        CHECK (a.type == Action::preset && a.index == 5);
        CHECK (tr (Profile::padGrid, 0x90, 99, 80).type == Action::panic);
        CHECK (tr (Profile::padGrid, 0xb0, 21, 77).type == Action::none); // control changes belong to the direct links
        a = tr (Profile::padGrid, 0xa0, 60, 55);
        CHECK (a.type == Action::slotPressure && a.index == 16 && a.value == 55);

        a = tr (Profile::pushUser, 0xb0, 71, 1);
        CHECK (a.type == Action::knobDelta && a.index == 0 && a.value == 1);
        a = tr (Profile::pushUser, 0xb0, 78, 0x7d);
        CHECK (a.type == Action::knobDelta && a.index == 7 && a.value == -3);
        a = tr (Profile::pushUser, 0xb0, 102, 127);
        CHECK (a.type == Action::buttonToggle && a.index == 0);
        CHECK (tr (Profile::pushUser, 0xb0, 102, 0).type == Action::none);
        a = tr (Profile::pushUser, 0xb0, 22, 127);
        CHECK (a.type == Action::preset && a.index == 2);
        CHECK (tr (Profile::pushUser, 0xb0, 55, 127).value == 1);
        CHECK (tr (Profile::pushUser, 0xb0, 44, 127).type == Action::regionsDelta);
        CHECK (tr (Profile::pushUser, 0x90, 0, 127).type == Action::none); // encoder touch
        CHECK (tr (Profile::pushUser, 0x90, 36, 100).type == Action::padDown);
        const uint8_t pressure[2] = { 0xd0, 80 };
        a = translate (Profile::pushUser, pressure, 2);
        CHECK (a.type == Action::allPressure && a.value == 80);
        a = tr (Profile::pushUser, 0xe0, 0, 64);
        CHECK (a.type == Action::sculptStrip && a.value == 64);
    });

    test ("controller maps: MiniLab 3 and Launch Control XL 3", [] {
        auto tr = [] (Profile p, int a, int b, int c) { const uint8_t m[3] = { (uint8_t) a, (uint8_t) b, (uint8_t) c }; return translate (p, m, 3); };
        const int keys[15] = { 48, 50, 52, 53, 55, 57, 59, 60, 62, 64, 65, 67, 69, 71, 72 };
        const int pads[15] = { 1, 2, 3, 4, 9, 10, 11, 12, 5, 6, 7, 8, 13, 14, 15 };
        for (int i = 0; i < 15; ++i)
        {
            const Action a = tr (Profile::miniLab3, 0x90, keys[i], 70);
            CHECK (a.type == Action::padDown && a.index + 1 == pads[i] && a.value == 70);
        }
        CHECK (tr (Profile::miniLab3, 0x90, 49, 70).type == Action::none);
        CHECK (tr (Profile::miniLab3, 0x99, 43, 100).type == Action::buttonToggle);
        Action a = tr (Profile::miniLab3, 0xb0, 117, 5);
        CHECK (a.type == Action::knob && a.index == 7);
        CHECK (tr (Profile::miniLab3, 0xb1, 117, 5).type == Action::none);

        a = tr (Profile::launchControlXl3, 0xbf, 13, 99);
        CHECK (a.type == Action::knob && a.index == 0 && a.value == 99);
        a = tr (Profile::launchControlXl3, 0xbf, 45, 127);
        CHECK (a.type == Action::padDown && a.index == 0 && a.value == -1);
        a = tr (Profile::launchControlXl3, 0xbf, 37, 0);
        CHECK (a.type == Action::padUp && a.index == 8);
        a = tr (Profile::launchControlXl3, 0xbf, 12, 64);
        CHECK (a.type == Action::buttonSet && a.index == 7 && a.value == 1);
        CHECK (tr (Profile::launchControlXl3, 0xb0, 13, 99).type == Action::none);
    });

    test ("Push LED frame reflects pads, buttons, regions and preset", [] {
        SurfaceState s;
        s.padsDown = 1u << 3;
        s.buttons[2] = true;
        s.regions = 4;
        s.preset = 1;
        s.keysDown = 1u << 9;
        const PushLeds f = pushLedFrame (s);
        CHECK (f.pads[3] == pushColour::white && f.pads[0] == pushColour::blue);
        CHECK (f.pads[18] == pushColour::green && f.pads[16] == pushColour::darkGrey && f.upper[2] == pushColour::green);
        CHECK (f.pads[24 + 9] == pushColour::white && f.pads[24 + 8] == pushColour::lightGrey && f.pads[24] == pushColour::darkGrey);
        CHECK (f.pads[24 + 4] == pushColour::off); // region 5 does not exist with 4 regions
        CHECK (f.pads[57] == pushColour::green && f.lower[1] == pushColour::white && f.pads[63] == pushColour::red);
        CHECK (f == pushLedFrame (s));
    });

    test ("synth renders audio for a note and falls silent after release", [] {
        Synth synth;
        synth.prepare (48000.0);
        Config cfg;
        std::vector<float> l (48000, 0.0f), r (48000, 0.0f);
        synth.handle ({ 0x90, 60, 100, 3 }, cfg);
        synth.render (l.data(), r.data(), 4800);
        double energy = 0;
        for (int i = 0; i < 4800; ++i) energy += l[(size_t) i] * l[(size_t) i];
        CHECK (energy > 1.0);
        CHECK_EQ (synth.activeVoices(), 1);
        synth.handle ({ 0x80, 60, 0, 3 }, cfg);
        for (int k = 0; k < 8; ++k)
        {
            std::fill (l.begin(), l.end(), 0.0f);
            std::fill (r.begin(), r.end(), 0.0f);
            synth.render (l.data(), r.data(), 48000);
        }
        CHECK_EQ (synth.activeVoices(), 0);
        float peak = 0;
        for (float v : l) peak = std::max (peak, std::fabs (v));
        CHECK (peak < 1.0e-3f);
        for (float v : l) CHECK (v == v); // no NaNs
    });

    test ("WebSocket accept key and hand-frame parser", [] {
        CHECK (webSocketAccept ("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
        Point p[4];
        CHECK_EQ (parseHands ("h 0.25 0.5 0.75 1.5", p, 4), 2);
        CHECK (p[0].x == 0.25f && p[0].h == 0.5f && p[1].h == 1.0f);
        CHECK_EQ (parseHands ("h", p, 4), 0);
        CHECK_EQ (parseHands ("x 1 2", p, 4), -1);
        CHECK_EQ (parseHands ("h 0.1 0.2 0.3 0.4 0.5 0.6 0.7 0.8 0.9 1.0", p, 4), 4);
    });

    std::printf ("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
