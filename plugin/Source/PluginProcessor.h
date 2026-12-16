#pragma once

#include "CameraTracker.h"
#include "HandLink.h"
#include "ControllerLinks.h"
#include "Shared.h"
#include "Synth.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace drift
{
struct FactoryPreset
{
    const char* name;
    int key, scale, octave, regions, mode, twoHand;
};
inline constexpr FactoryPreset kPresets[6] = {
    { "B minor keys", 11, 1, 3, 8, 0, 0 },
    { "Chord wash", 11, 1, 3, 4, 1, 0 },
    { "Penta lead", 4, 8, 4, 12, 0, 0 },
    { "Filter sweep", 11, 1, 3, 1, 2, 0 },
    { "Mod quad", 11, 1, 3, 4, 2, 0 },
    { "Two-hand duo", 0, 0, 3, 8, 0, 1 },
};

class DriftProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    DriftProcessor();
    ~DriftProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Drift"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    bool supportsMPE() const override { return true; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- used by the editor and the controllers -------------------------------------------
    juce::AudioProcessorValueTreeState apvts;
    HandHub hub;
    ActionQueue actions;
    SnapshotBox snapshot;
    CameraTracker camera { hub };
    std::unique_ptr<HandLink> link;
    std::unique_ptr<ControllerLinks> controllers;

    Config readConfig() const;
    void choosePreset (int index) { pendingPreset = index; }
    int currentPreset() const { return (int) presetParam->load(); }
    juce::String trackerStatus() const;

private:
    void timerCallback() override;
    void apply (const Action& a);
    void syncSurfaceParams();
    juce::String stateJson();
    SurfaceState surfaceState();
    void setParam (const juce::String& id, float plainValue);

    Engine engine;
    HandTracks tracks;
    Synth synth;

    // Cached so the audio thread never looks a parameter up by name.
    struct ParamRefs
    {
        std::atomic<float> *mode, *regions, *key, *scale, *octave, *twoHand, *ceiling, *output, *channel, *swayBend, *buttonMode, *padVel, *controller, *ctrlLink, *synthOn, *volume, *attack, *release, *cutoff, *resonance, *delayMix, *delayTime, *pressDepth;
    } p {};
    std::atomic<float>* knobParams[8] = {};
    std::atomic<float>* buttonParams[8] = {};
    std::atomic<float>* presetParam = nullptr;
    int lastKnobParam[8], lastButtonParam[8];

    // audio thread -> message thread
    std::atomic<int> pendingKnob[8], pendingButton[8];
    std::atomic<int> pendingPreset { -1 }, pendingOctave { 0 }, pendingRegions { 0 };
    std::atomic<bool> announceMpe { true };
    std::atomic<int> lastPreset { 0 };
    std::atomic<bool> loadingState { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DriftProcessor)
};
} // namespace drift
