// Loads a built Drift plug-in the way a DAW does and checks the things a DAW relies on:
// it reports MIDI in and out, exposes few enough parameters for Live to map them all,
// turns controller notes into MIDI output, and produces sound.
//
//   drift_host_test <path to Drift.vst3 or Drift.component>            run the checks
//   drift_host_test <path> serve <seconds>                             stay alive, print MIDI out
//                                                                      (for testing the browser tracker)
#include <juce_audio_utils/juce_audio_utils.h>

#include <cstdio>

static int failures = 0;
static void check (bool ok, const juce::String& what)
{
    std::printf ("%s %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
    if (! ok)
        ++failures;
}

static juce::String describe (const juce::MidiMessage& m)
{
    const auto* d = m.getRawData();
    juce::String s;
    for (int i = 0; i < m.getRawDataSize(); ++i)
        s << (i ? " " : "") << (int) d[i];
    return s;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2)
    {
        std::printf ("usage: drift_host_test <plug-in path> [serve <seconds>]\n");
        return 2;
    }
    const juce::String path = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]).getFullPathName();
    const bool serve = argc >= 4 && juce::String (argv[2]) == "serve";

    juce::AudioPluginFormatManager formats;
    formats.addFormat (new juce::VST3PluginFormat());
    formats.addFormat (new juce::AudioUnitPluginFormat());

    juce::OwnedArray<juce::PluginDescription> found;
    for (auto* format : formats.getFormats())
        if (format->fileMightContainThisPluginType (path))
            format->findAllTypesForFile (found, path);
    check (found.size() == 1, "found one plug-in in " + path);
    if (found.isEmpty())
        return 1;

    const double sampleRate = 48000.0;
    const int blockSize = 512;
    juce::String error;
    auto plugin = formats.createPluginInstance (*found[0], sampleRate, blockSize, error);
    check (plugin != nullptr, "instantiated " + found[0]->pluginFormatName + " '" + found[0]->name + "' " + error);
    if (plugin == nullptr)
        return 1;

    check (found[0]->isInstrument, "is an instrument");
    check (plugin->acceptsMidi(), "accepts MIDI");
    check (plugin->producesMidi(), "produces MIDI");
    const auto& params = plugin->getParameters();
    check (params.size() <= 64, juce::String (params.size()) + " parameters (Live maps them all automatically up to 64)");
    juce::String firstPage;
    for (int i = 0; i < juce::jmin (8, params.size()); ++i)
        firstPage << (i ? ", " : "") << params[i]->getName (32);
    std::printf ("     first Push page: %s\n", firstPage.toRawUTF8());

    plugin->enableAllBuses();
    plugin->prepareToPlay (sampleRate, blockSize);
    juce::AudioBuffer<float> buffer (juce::jmax (2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), blockSize);

    if (serve)
    {
        const double seconds = juce::String (argv[3]).getDoubleValue();
        std::printf ("serving for %.0f s: open http://127.0.0.1:47800/ (or the next free port)\n", seconds);
        std::fflush (stdout);
        const auto end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
        int notes = 0, others = 0;
        while (juce::Time::getMillisecondCounterHiRes() < end)
        {
            juce::MidiBuffer midi;
            buffer.clear();
            plugin->processBlock (buffer, midi);
            for (const auto meta : midi)
            {
                const auto m = meta.getMessage();
                if (m.isNoteOnOrOff())
                {
                    ++notes;
                    std::printf ("midi out: %s\n", describe (m).toRawUTF8());
                    std::fflush (stdout);
                }
                else
                    ++others;
            }
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        }
        std::printf ("served: %d note messages, %d other messages\n", notes, others);
        plugin->releaseResources();
        return 0;
    }

    // A controller note (36 = pad 1 in the default pad-grid map) must come out as a scale note.
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100), 0);
    buffer.clear();
    plugin->processBlock (buffer, midi);
    bool noteOn = false, passedThrough = false;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        std::printf ("     midi out: %s\n", describe (m).toRawUTF8());
        noteOn = noteOn || (m.isNoteOn() && m.getNoteNumber() == 47 && m.getVelocity() == 100);
        passedThrough = passedThrough || (m.isNoteOn() && m.getNoteNumber() == 36);
    }
    check (noteOn, "controller note 36 -> pad 1 -> MIDI out note 47 (B2), velocity kept");
    check (! passedThrough, "controller input is not passed through");

    double energy = 0;
    for (int block = 0; block < 20; ++block)
    {
        juce::MidiBuffer none;
        buffer.clear();
        plugin->processBlock (buffer, none);
        energy += buffer.getRMSLevel (0, 0, blockSize) + buffer.getRMSLevel (1, 0, blockSize);
    }
    check (energy > 0.01, "built-in synth produces audio (level " + juce::String (energy, 3) + ")");

    // Turning the Knob 1 parameter (what a Push encoder does) must send its control change.
    int knobIndex = -1;
    for (int i = 0; i < params.size(); ++i)
        if (params[i]->getName (32) == "Knob 1")
            knobIndex = i;
    check (knobIndex == 8, "Knob 1 is the first parameter of the second Push page");
    bool knobCc = false;
    if (knobIndex >= 0)
    {
        params[knobIndex]->setValueNotifyingHost (1.0f);
        for (int block = 0; block < 4 && ! knobCc; ++block)
        {
            juce::MidiBuffer out;
            buffer.clear();
            plugin->processBlock (buffer, out);
            for (const auto meta : out)
                knobCc = knobCc || (meta.getMessage().isController() && meta.getMessage().getControllerNumber() == 20
                                    && meta.getMessage().getControllerValue() == 127);
        }
    }
    check (knobCc, "Knob 1 parameter -> MIDI out CC 20 = 127");

    juce::MidiBuffer release;
    release.addEvent (juce::MidiMessage::noteOff (1, 36), 0);
    buffer.clear();
    plugin->processBlock (buffer, release);
    bool noteOff = false;
    for (const auto meta : release)
        noteOff = noteOff || (meta.getMessage().isNoteOff() && meta.getMessage().getNoteNumber() == 47);
    check (noteOff, "releasing the pad sends the note-off");

    // State round trip: what a project save/load does.
    params[1]->setValueNotifyingHost (1.0f); // Regions -> 12
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    params[1]->setValueNotifyingHost (0.0f);
    plugin->setStateInformation (state.getData(), (int) state.getSize());
    check (params[1]->getValue() > 0.99f, "state saves and restores");

    plugin->releaseResources();
    plugin.reset();
    std::printf ("\n%s\n", failures == 0 ? "all host checks passed" : "host checks FAILED");
    return failures == 0 ? 0 : 1;
}
