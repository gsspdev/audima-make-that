// Renders the plug-in's editor to a PNG without a DAW, to check the layout.
//   drift_ui_snapshot <output.png>
#include "../Source/PluginProcessor.h"

#include <juce_audio_utils/juce_audio_utils.h>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2)
        return 2;
    std::unique_ptr<juce::AudioProcessor> processor (createPluginFilter());
    auto* drift = dynamic_cast<drift::DriftProcessor*> (processor.get());
    processor->setPlayConfigDetails (0, 2, 48000.0, 512);
    processor->prepareToPlay (48000.0, 512);

    // Put the instrument in a lively state: a mouse "hand" in the field, a pad and a button held.
    const drift::Point hand { 0.42f, 0.35f };
    drift->actions.push ({ drift::Action::padDown, 2, 100 });
    drift->actions.push ({ drift::Action::buttonToggle, 1, 0 });
    juce::AudioBuffer<float> buffer (2, 512);
    for (int i = 0; i < 40; ++i)
    {
        drift->hub.push (drift::HandHub::mouse, &hand, 1, juce::Time::getMillisecondCounterHiRes());
        juce::MidiBuffer midi;
        processor->processBlock (buffer, midi);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (15);
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor (processor->createEditor());
    for (int i = 0; i < 10; ++i)
    {
        drift->hub.push (drift::HandHub::mouse, &hand, 1, juce::Time::getMillisecondCounterHiRes());
        juce::MidiBuffer midi;
        processor->processBlock (buffer, midi);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (40);
    }
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
    juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
    out.deleteFile();
    juce::FileOutputStream stream (out);
    const bool ok = stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream);
    std::printf ("%s %s (%d x %d)\n", ok ? "wrote" : "could not write", out.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    editor.reset();
    return ok ? 0 : 1;
}
