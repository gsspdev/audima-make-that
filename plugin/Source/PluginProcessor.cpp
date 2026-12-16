#include "PluginProcessor.h"

#include "PluginEditor.h"

#include <dlfcn.h>

namespace drift
{
using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

static juce::StringArray noteNamesAscii() { return { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" }; }

static juce::StringArray scaleNames()
{
    juce::StringArray names;
    for (const auto& s : kScales)
        names.add (s.name);
    return names;
}

// The order below is the order Live shows the parameters in, eight per page on Push:
//   1 Layout . 2 Knobs . 3 Buttons . 4 Output & control . 5 Synth
static Layout createLayout()
{
    Layout layout;
    const auto id = [] (const char* s) { return juce::ParameterID { s, 1 }; };
    const auto choice = [&] (const char* pid, const char* name, juce::StringArray items, int def) {
        layout.add (std::make_unique<juce::AudioParameterChoice> (id (pid), name, items, def));
    };
    const auto integer = [&] (const juce::String& pid, const juce::String& name, int lo, int hi, int def) {
        layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { pid, 1 }, name, lo, hi, def));
    };
    const auto real = [&] (const char* pid, const char* name, float lo, float hi, float def, float skewMid = 0.0f) {
        juce::NormalisableRange<float> range (lo, hi, 0.0f);
        if (skewMid > 0.0f)
            range.setSkewForCentre (skewMid);
        const auto attributes = juce::AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float value, int) { return juce::String (value, 2); });
        layout.add (std::make_unique<juce::AudioParameterFloat> (id (pid), name, range, def, attributes));
    };
    const auto toggle = [&] (const juce::String& pid, const juce::String& name, bool def) {
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { pid, 1 }, name, def));
    };

    juce::StringArray presetNames;
    for (int i = 0; i < 6; ++i)
        presetNames.add (juce::String (i + 1) + " " + kPresets[i].name);

    // Page 1: layout
    choice ("mode", "Mode", { "Notes", "Chords", "Mod" }, 0);
    integer ("regions", "Regions", 1, 12, 8);
    choice ("key", "Key", noteNamesAscii(), 11);
    choice ("scale", "Scale", scaleNames(), 1);
    integer ("octave", "Octave", 0, 7, 3);
    choice ("twoHand", "2nd Hand", { "Sculpt", "Play" }, 0);
    real ("ceiling", "Ceiling", 0.4f, 0.98f, 0.8f);
    choice ("preset", "Preset", presetNames, 0);
    // Page 2: the eight knobs
    for (int i = 0; i < 8; ++i)
        integer ("knob" + juce::String (i + 1), "Knob " + juce::String (i + 1), 0, 127, 64);
    // Page 3: the eight buttons
    for (int i = 0; i < 8; ++i)
        toggle ("button" + juce::String (i + 1), "Button " + juce::String (i + 1), false);
    // Page 4: output and control
    choice ("output", "MIDI Out", { "Standard", "MPE" }, 0);
    integer ("channel", "Channel", 1, 16, 1);
    real ("swayBend", "Sway Bend", 0.0f, 12.0f, 0.0f);
    choice ("buttonMode", "Btn Mode", { "Toggle", "Momentary" }, 0);
    integer ("padVel", "Pad Vel", 1, 127, 100);
    choice ("controller", "Controller", juce::StringArray (kProfileNames, 4), 0);
    toggle ("ctrlLink", "Ctrl Link", true);
    toggle ("synthOn", "Synth On", true);
    // Page 5: the built-in synth
    real ("volume", "Volume", 0.0f, 1.0f, 0.6f);
    real ("attack", "Attack", 0.003f, 0.5f, 0.008f, 0.05f);
    real ("release", "Release", 0.05f, 3.0f, 0.35f, 0.5f);
    real ("cutoff", "Cutoff", 0.0f, 1.0f, 0.45f);
    real ("resonance", "Resonance", 0.0f, 1.0f, 0.25f);
    real ("delayMix", "Delay Mix", 0.0f, 1.0f, 0.18f);
    real ("delayTime", "Delay Time", 0.05f, 0.75f, 0.33f);
    real ("pressDepth", "Press>Filter", 0.0f, 1.0f, 0.6f);
    return layout;
}

/** The folder inside this plug-in's bundle that holds the browser tracker. */
static juce::File trackerFolder()
{
    Dl_info info;
    if (dladdr ((const void*) &trackerFolder, &info) != 0 && info.dli_fname != nullptr)
        return juce::File (juce::String::fromUTF8 (info.dli_fname)).getParentDirectory().getParentDirectory().getChildFile ("Resources/tracker");
    return {};
}

DriftProcessor::DriftProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "DRIFT", createLayout())
{
    for (int i = 0; i < 8; ++i)
    {
        knobParams[i] = apvts.getRawParameterValue ("knob" + juce::String (i + 1));
        buttonParams[i] = apvts.getRawParameterValue ("button" + juce::String (i + 1));
        lastKnobParam[i] = 64;
        lastButtonParam[i] = 0;
        pendingKnob[i] = -1;
        pendingButton[i] = -1;
    }
    presetParam = apvts.getRawParameterValue ("preset");
    p.mode = apvts.getRawParameterValue ("mode");
    p.regions = apvts.getRawParameterValue ("regions");
    p.key = apvts.getRawParameterValue ("key");
    p.scale = apvts.getRawParameterValue ("scale");
    p.octave = apvts.getRawParameterValue ("octave");
    p.twoHand = apvts.getRawParameterValue ("twoHand");
    p.ceiling = apvts.getRawParameterValue ("ceiling");
    p.output = apvts.getRawParameterValue ("output");
    p.channel = apvts.getRawParameterValue ("channel");
    p.swayBend = apvts.getRawParameterValue ("swayBend");
    p.buttonMode = apvts.getRawParameterValue ("buttonMode");
    p.padVel = apvts.getRawParameterValue ("padVel");
    p.controller = apvts.getRawParameterValue ("controller");
    p.ctrlLink = apvts.getRawParameterValue ("ctrlLink");
    p.synthOn = apvts.getRawParameterValue ("synthOn");
    p.volume = apvts.getRawParameterValue ("volume");
    p.attack = apvts.getRawParameterValue ("attack");
    p.release = apvts.getRawParameterValue ("release");
    p.cutoff = apvts.getRawParameterValue ("cutoff");
    p.resonance = apvts.getRawParameterValue ("resonance");
    p.delayMix = apvts.getRawParameterValue ("delayMix");
    p.delayTime = apvts.getRawParameterValue ("delayTime");
    p.pressDepth = apvts.getRawParameterValue ("pressDepth");

    link = std::make_unique<HandLink> (hub, trackerFolder(), [this] { return stateJson(); });
    controllers = std::make_unique<ControllerLinks> ([this] (const Action& a) { actions.push (a); }, [this] { return surfaceState(); });
    startTimerHz (30);
}

DriftProcessor::~DriftProcessor()
{
    stopTimer();
    controllers.reset();
    link.reset();
    camera.stop();
}

bool DriftProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() && layouts.getMainInputChannelSet().isDisabled();
}

void DriftProcessor::prepareToPlay (double sampleRate, int)
{
    synth.prepare (sampleRate);
    announceMpe = true;
}

Config DriftProcessor::readConfig() const
{
    Config c;
    c.mode = (Mode) (int) p.mode->load();
    c.regions = (int) p.regions->load();
    c.key = (int) p.key->load();
    c.scale = (int) p.scale->load();
    c.octave = (int) p.octave->load();
    c.twoHand = (TwoHand) (int) p.twoHand->load();
    c.ceiling = p.ceiling->load();
    c.output = (Output) (int) p.output->load();
    c.channel = (int) p.channel->load();
    c.swayBend = p.swayBend->load();
    c.buttonToggle = (int) p.buttonMode->load() == 0;
    c.padVelocity = (int) p.padVel->load();
    return c;
}

void DriftProcessor::apply (const Action& a)
{
    switch (a.type)
    {
        case Action::padDown: engine.padDown (a.index, a.value); break;
        case Action::padUp: engine.padUp (a.index); break;
        case Action::regionDown: engine.regionKeyDown (a.index, a.index % 8, gridOctaveShift (a.index), a.value); break;
        case Action::regionUp: engine.regionKeyUp (a.index); break;
        case Action::slotPressure: engine.slotPressure (a.index, a.value); break;
        case Action::allPressure: engine.allSlotsPressure (a.value); break;
        case Action::knob: engine.setKnob (a.index, a.value); break;
        case Action::knobDelta: engine.setKnob (a.index, engine.knobs[a.index & 7] + a.value); break;
        case Action::buttonToggle: engine.buttonToggle (a.index & 7); break;
        case Action::buttonSet: engine.buttonSet (a.index, a.value != 0); break;
        case Action::keyDown: engine.keyDown (a.index); break;
        case Action::keyUp: engine.keyUp (a.index); break;
        case Action::preset: pendingPreset = a.index; break;
        case Action::octaveDelta: pendingOctave += a.value; break;
        case Action::regionsDelta: pendingRegions += a.value; break;
        case Action::sculptStrip: engine.sculptStrip (a.value); break;
        case Action::panic: engine.panic(); break;
        case Action::none: break;
    }
}

/** A controller moved a knob or button: tell the message thread so the host parameter follows. */
void DriftProcessor::syncSurfaceParams()
{
    for (int i = 0; i < 8; ++i)
    {
        if (engine.knobs[i] != lastKnobParam[i])
        {
            lastKnobParam[i] = engine.knobs[i];
            pendingKnob[i] = engine.knobs[i];
        }
        const int on = engine.buttons[i] ? 1 : 0;
        if (on != lastButtonParam[i])
        {
            lastButtonParam[i] = on;
            pendingButton[i] = on;
        }
    }
}

void DriftProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    const double now = juce::Time::getMillisecondCounterHiRes();

    // 1. Settings. A change of key, layout or output releases held notes first.
    engine.setConfig (readConfig());
    if (announceMpe.exchange (false))
        engine.announceMpe();

    // 2. Knobs and buttons moved from the host, Push's encoders or the editor.
    for (int i = 0; i < 8; ++i)
    {
        const int knob = (int) std::lround (knobParams[i]->load());
        if (knob != lastKnobParam[i])
        {
            lastKnobParam[i] = knob;
            engine.setKnob (i, knob);
        }
        const int on = buttonParams[i]->load() > 0.5f ? 1 : 0;
        if (on != lastButtonParam[i])
        {
            lastButtonParam[i] = on;
            engine.buttonSet (i, on != 0);
        }
    }

    // 3. Incoming MIDI is controller input (pads, buttons, knobs); it is not passed through.
    const auto profile = (Profile) (int) p.controller->load();
    for (const auto meta : midi)
        apply (translate (profile, meta.data, meta.numBytes));
    midi.clear();

    // 4. Actions from the editor and from Push's User Port.
    Action queued[64];
    const int numQueued = actions.drain (queued, 64);
    for (int i = 0; i < numQueued; ++i)
        apply (queued[i]);
    syncSurfaceParams();

    // 5. Hands.
    Point points[kMaxHands];
    int numPoints = 0;
    if (hub.pull (points, numPoints, now))
    {
        tracks.update (points, numPoints, now);
        engine.update (tracks.tracks, tracks.count, now);
    }

    // 6. Everything the engine produced goes to the MIDI output and to the built-in synth.
    for (const auto& m : engine.out)
    {
        midi.addEvent (m.size == 2 ? juce::MidiMessage (m.status, m.d1) : juce::MidiMessage (m.status, m.d1, m.d2), 0);
        synth.handle (m, engine.cfg);
    }
    engine.out.clear();

    Synth::Params sp;
    sp.enabled = p.synthOn->load() > 0.5f;
    sp.volume = p.volume->load();
    sp.attack = p.attack->load();
    sp.release = p.release->load();
    sp.cutoff = p.cutoff->load();
    sp.resonance = p.resonance->load();
    sp.delayMix = p.delayMix->load();
    sp.delayTime = p.delayTime->load();
    sp.pressDepth = p.pressDepth->load();
    synth.setParams (sp);
    if (buffer.getNumChannels() >= 2)
        synth.render (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples());

    // 7. A picture of the current state for the editor, the tracker page and Push's LEDs.
    Snapshot s;
    for (const auto& hand : engine.hands)
        if (hand.used && s.numHands < kMaxHands)
            s.hands[s.numHands++] = { hand.x, hand.h, (int) hand.role, hand.inField };
    s.activeRegions = engine.activeRegions();
    s.padsDown = engine.padsDown();
    s.keysDown = engine.keysDown();
    for (int i = 0; i < 8; ++i)
    {
        s.buttons[i] = engine.buttons[i];
        s.knobs[i] = engine.knobs[i];
    }
    s.press = engine.ccValue (engine.cfg.cc.press);
    s.pulse = engine.ccValue (engine.cfg.cc.pulse);
    s.sway = engine.ccValue (engine.cfg.cc.sway);
    s.voices = synth.activeVoices();
    std::memcpy (s.lastEvent, engine.lastEvent, sizeof (s.lastEvent));
    snapshot.write (s);
}

// ---- message thread ------------------------------------------------------------------------
void DriftProcessor::setParam (const juce::String& pid, float plainValue)
{
    if (auto* param = apvts.getParameter (pid))
    {
        const float normalised = param->convertTo0to1 (plainValue);
        if (std::abs (normalised - param->getValue()) < 1.0e-6f)
            return;
        param->beginChangeGesture();
        param->setValueNotifyingHost (normalised);
        param->endChangeGesture();
    }
}

void DriftProcessor::timerCallback()
{
    for (int i = 0; i < 8; ++i)
    {
        const int knob = pendingKnob[i].exchange (-1);
        if (knob >= 0)
            setParam ("knob" + juce::String (i + 1), (float) knob);
        const int on = pendingButton[i].exchange (-1);
        if (on >= 0)
            setParam ("button" + juce::String (i + 1), (float) on);
    }
    const int chosen = pendingPreset.exchange (-1);
    if (chosen >= 0)
        setParam ("preset", (float) chosen);
    if (const int d = pendingOctave.exchange (0))
        setParam ("octave", (float) juce::jlimit (0, 7, (int) p.octave->load() + d));
    if (const int d = pendingRegions.exchange (0))
        setParam ("regions", (float) juce::jlimit (1, 12, (int) p.regions->load() + d));

    // Choosing a preset rewrites the layout parameters (but loading a saved project does not).
    const int current = currentPreset();
    if (! loadingState.load() && current != lastPreset.load())
    {
        lastPreset = current;
        const auto& preset = kPresets[juce::jlimit (0, 5, current)];
        setParam ("key", (float) preset.key);
        setParam ("scale", (float) preset.scale);
        setParam ("octave", (float) preset.octave);
        setParam ("regions", (float) preset.regions);
        setParam ("mode", (float) preset.mode);
        setParam ("twoHand", (float) preset.twoHand);
    }

    controllers->setEnabled (p.ctrlLink->load() > 0.5f);
}

SurfaceState DriftProcessor::surfaceState()
{
    const Snapshot snap = snapshot.read();
    SurfaceState s;
    s.padsDown = snap.padsDown;
    s.keysDown = snap.keysDown;
    s.activeRegions = snap.activeRegions;
    for (int i = 0; i < 8; ++i)
        s.buttons[i] = snap.buttons[i];
    s.regions = (int) p.regions->load();
    s.mode = (Mode) (int) p.mode->load();
    s.preset = currentPreset();
    return s;
}

juce::String DriftProcessor::stateJson()
{
    const Config c = readConfig();
    const Snapshot snap = snapshot.read();
    juce::String labels;
    for (int i = 0; i < c.regions; ++i)
        labels << (i ? "," : "") << "\"" << juce::String::fromUTF8 (regionLabel (c.mode, c.key, c.scale, c.octave, i).c_str()) << "\"";
    return "{\"regions\":" + juce::String (c.regions) + ",\"ceiling\":" + juce::String (c.ceiling, 3)
           + ",\"active\":" + juce::String ((int) snap.activeRegions) + ",\"labels\":[" + labels + "]"
           + ",\"tracker\":" + juce::String (hub.tracker()) + ",\"controllers\":\"" + controllers->getLinkedNames().replace ("\"", "'") + "\"}";
}

juce::String DriftProcessor::trackerStatus() const
{
    switch (hub.tracker())
    {
        case HandHub::browser: return "tracking: browser (MediaPipe)";
        case HandHub::camera: return "tracking: built-in camera";
        default: break;
    }
    return link->getClientCount() > 0 ? "browser tracker connected" : "no tracker running";
}

void DriftProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void DriftProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            loadingState = true; // the saved layout wins over the preset's defaults
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            lastPreset = currentPreset();
            loadingState = false;
        }
}

juce::AudioProcessorEditor* DriftProcessor::createEditor() { return new DriftEditor (*this); }
} // namespace drift

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new drift::DriftProcessor(); }
