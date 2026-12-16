#pragma once

#include "PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace drift
{
/** The playing field: regions, hands, the camera picture and the LED strip. Drag to play with the mouse. */
class StageView : public juce::Component
{
public:
    explicit StageView (DriftProcessor& p) : proc (p) {}

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent&) override;

    /** Called on the editor's timer: keeps a held mouse "hand" alive and picks up new camera frames. */
    void tick();

    Snapshot snap;

private:
    DriftProcessor& proc;
    juce::Image cameraImage;
    uint32_t cameraFrame = 0;
    bool mouseHeld = false;
    Point mousePoint;
};

/** The 16 pads: upper row 9-16, lower row 1-8. */
class PadGrid : public juce::Component
{
public:
    explicit PadGrid (DriftProcessor& p) : proc (p) {}

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent&) override;

    uint32_t down = 0;

private:
    DriftProcessor& proc;
    int held = -1;
    int padAt (juce::Point<int> pos) const;
};

class DriftEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit DriftEditor (DriftProcessor&);
    ~DriftEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    using APVTS = juce::AudioProcessorValueTreeState;
    struct Dial
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<APVTS::SliderAttachment> attachment;
    };
    struct Row
    {
        juce::Label label;
        std::unique_ptr<juce::Component> control;
        std::unique_ptr<APVTS::ComboBoxAttachment> combo;
        std::unique_ptr<APVTS::SliderAttachment> slider;
        std::unique_ptr<APVTS::ButtonAttachment> button;
    };

    void timerCallback() override;
    void addDial (juce::OwnedArray<Dial>& list, const juce::String& paramId, const juce::String& name);
    void addCombo (const juce::String& paramId, const juce::String& name);
    void addBar (const juce::String& paramId, const juce::String& name);
    void addToggle (const juce::String& paramId, const juce::String& name);
    void pollKeys();

    DriftProcessor& proc;
    juce::LookAndFeel_V4 look;
    StageView stage;
    PadGrid pads;
    juce::Label display, status, info;
    juce::TextButton cameraButton { "Start camera" }, browserButton { "Open browser tracker" };
    juce::OwnedArray<Dial> knobs, synthDials;
    juce::OwnedArray<Row> rows;
    juce::OwnedArray<juce::TextButton> buttons, presets;
    juce::OwnedArray<APVTS::ButtonAttachment> buttonAttachments;
    bool keysDown[24] = {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DriftEditor)
};
} // namespace drift
