#include "PluginEditor.h"

namespace drift
{
namespace colours
{
    const juce::Colour bg { 0xff0d0f12 }, panel { 0xff171a1f }, panel2 { 0xff1f232a }, line { 0xff2b3038 };
    const juce::Colour text { 0xffe8eaed }, dim { 0xff8b929c }, accent { 0xff5ee6c4 }, accent2 { 0xffff9f5a };
}

// Lower pads, upper pads, buttons: the same order as Engine::keyDown.
static const char kKeyChars[24] = { 'A', 'S', 'D', 'F', 'J', 'K', 'L', ';', 'Q', 'W', 'E', 'R', 'U', 'I', 'O', 'P', 'Z', 'X', 'C', 'V', 'N', 'M', ',', '.' };

static juce::Colour regionColour (int i, int n, float lightness, float alpha)
{
    const float hue = std::fmod (165.0f + (float) i * 300.0f / (float) n, 360.0f) / 360.0f;
    return juce::Colour::fromHSL (hue, 0.85f, lightness, alpha);
}

static juce::Font font (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
}

// ---- stage ---------------------------------------------------------------------------------
void StageView::tick()
{
    if (mouseHeld)
        proc.hub.push (HandHub::mouse, &mousePoint, 1, juce::Time::getMillisecondCounterHiRes());

    auto& pv = proc.camera.preview();
    pv.lock.lock();
    if (pv.frame != cameraFrame)
    {
        cameraFrame = pv.frame;
        if (pv.width > 0 && pv.height > 0)
        {
            if (cameraImage.getWidth() != pv.width || cameraImage.getHeight() != pv.height)
                cameraImage = juce::Image (juce::Image::ARGB, pv.width, pv.height, false);
            juce::Image::BitmapData data (cameraImage, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < pv.height; ++y)
                for (int x = 0; x < pv.width; ++x)
                    data.setPixelColour (x, y, juce::Colour (pv.argb[(size_t) (y * pv.width + x)]));
        }
        else
        {
            cameraImage = {};
        }
    }
    pv.lock.unlock();
    repaint();
}

void StageView::mouseDrag (const juce::MouseEvent& e)
{
    mouseHeld = true;
    mousePoint.x = juce::jlimit (0.0f, 1.0f, e.position.x / (float) getWidth());
    mousePoint.h = juce::jlimit (0.0f, 1.0f, 1.0f - e.position.y / (float) (getHeight() - 16));
    proc.hub.push (HandHub::mouse, &mousePoint, 1, juce::Time::getMillisecondCounterHiRes());
}

void StageView::mouseUp (const juce::MouseEvent&)
{
    mouseHeld = false;
    proc.hub.push (HandHub::mouse, nullptr, 0, juce::Time::getMillisecondCounterHiRes());
}

void StageView::paint (juce::Graphics& g)
{
    const Config c = proc.readConfig();
    const auto bounds = getLocalBounds().toFloat();
    const auto field = bounds.withTrimmedBottom (16.0f);
    const float W = field.getWidth(), H = field.getHeight();
    const float top = (1.0f - c.ceiling) * H;
    const int n = c.regions;

    g.fillAll (juce::Colour (0xff07080a));
    if (cameraImage.isValid())
    {
        g.setOpacity (0.5f);
        g.drawImageTransformed (cameraImage, juce::AffineTransform::scale (-W / (float) cameraImage.getWidth(), H / (float) cameraImage.getHeight()).translated (W, 0.0f));
        g.setOpacity (1.0f);
    }

    for (int i = 0; i < n; ++i)
    {
        const float x = W * (float) i / (float) n, w = W / (float) n;
        const bool on = (snap.activeRegions >> i) & 1;
        g.setColour (regionColour (i, n, 0.58f, on ? 0.42f : 0.1f));
        g.fillRect (x, top, w, H - top);
        g.setColour (regionColour (i, n, on ? 0.92f : 0.72f, on ? 1.0f : 0.85f));
        g.setFont (font (juce::jlimit (11.0f, 20.0f, w * 0.3f), true));
        g.drawText (juce::String::fromUTF8 (regionLabel (c.mode, c.key, c.scale, c.octave, i).c_str()),
                    juce::Rectangle<float> (x, H - 28.0f, w, 22.0f), juce::Justification::centred);
        if (i > 0)
        {
            g.setColour (juce::Colours::white.withAlpha (0.16f));
            g.fillRect (x, top, 1.0f, H - top);
        }
    }

    g.setColour (juce::Colours::white.withAlpha (0.5f));
    const float dashes[2] = { 6.0f, 6.0f };
    g.drawDashedLine ({ 0.0f, top, W, top }, dashes, 2, 1.0f);
    g.setFont (font (11.0f));
    g.setColour (juce::Colours::white.withAlpha (0.6f));
    g.drawText ("above this line: out of the field (silent)", juce::Rectangle<float> (10.0f, std::max (0.0f, top - 18.0f), 320.0f, 16.0f), juce::Justification::centredLeft);

    for (int i = 0; i < snap.numHands; ++i)
    {
        const auto& hand = snap.hands[i];
        const bool sculpt = hand.role == (int) Role::sculpt;
        const auto colour = sculpt ? colours::accent2 : (hand.inField ? colours::accent : juce::Colour (0xff9aa3ad));
        const float x = hand.x * W, y = (1.0f - hand.h) * H, r = (hand.inField || sculpt) ? 16.0f : 10.0f;
        g.setColour (colour.withAlpha (0.33f));
        g.fillEllipse (x - r, y - r, r * 2.0f, r * 2.0f);
        g.setColour (colour);
        g.drawEllipse (x - r, y - r, r * 2.0f, r * 2.0f, 2.0f);
        g.setColour (juce::Colours::white);
        g.setFont (font (11.0f, true));
        g.drawText (sculpt ? "SCULPT" : (hand.inField ? "PLAY" : ""), juce::Rectangle<float> (x - 40.0f, y - 36.0f, 80.0f, 14.0f), juce::Justification::centred);
    }

    if (snap.numHands == 0 && ! cameraImage.isValid())
    {
        g.setColour (colours::text);
        g.setFont (font (14.0f, true));
        g.drawText ("Start a tracker, or drag here to play with the mouse", juce::Rectangle<float> (0.0f, top * 0.2f, W, 20.0f), juce::Justification::centred);
        g.setColour (colours::dim);
        g.setFont (font (12.0f));
        g.drawText (juce::String::fromUTF8 ("Drop in to strike \xc2\xb7 slide sideways to glide \xc2\xb7 raise to pulse \xc2\xb7 lift out to release"),
                    juce::Rectangle<float> (0.0f, top * 0.2f + 22.0f, W, 18.0f), juce::Justification::centred);
    }

    // LED strip
    const auto strip = bounds.withTop (bounds.getBottom() - 16.0f);
    g.setColour (juce::Colour (0xff050607));
    g.fillRect (strip);
    const int leds = 80;
    const float step = W / (float) leds;
    for (int j = 0; j < leds; ++j)
    {
        const float cx = ((float) j + 0.5f) / (float) leds;
        const int region = std::min (n - 1, (int) (cx * (float) n));
        float light = ((snap.activeRegions >> region) & 1) ? 0.30f : 0.11f, sat = 0.8f;
        for (int i = 0; i < snap.numHands; ++i)
        {
            const auto& hand = snap.hands[i];
            const bool sculpt = hand.role == (int) Role::sculpt;
            const float d = (cx - hand.x) / 0.022f, glow = std::exp (-d * d);
            const float reach = sculpt ? 0.8f : (hand.inField ? 0.5f + 0.5f * (1.0f - hand.h / c.ceiling) : 0.2f);
            light += glow * reach * 0.6f;
            if (sculpt)
                sat -= glow * 0.7f;
        }
        const float hue = std::fmod (165.0f + (float) region * 300.0f / (float) n, 360.0f) / 360.0f;
        g.setColour (juce::Colour::fromHSL (hue, juce::jlimit (0.0f, 1.0f, sat), std::min (0.88f, light), 1.0f));
        g.fillRoundedRectangle (strip.getX() + (float) j * step + step * 0.18f, strip.getY() + 5.0f, step * 0.64f, 6.0f, 2.0f);
    }
    g.setColour (colours::line);
    g.drawRect (getLocalBounds());
}

// ---- pads ----------------------------------------------------------------------------------
int PadGrid::padAt (juce::Point<int> pos) const
{
    const int col = juce::jlimit (0, 7, pos.x * 8 / std::max (1, getWidth()));
    const bool upper = pos.y < getHeight() / 2;
    return col + (upper ? 8 : 0);
}

void PadGrid::mouseDown (const juce::MouseEvent& e)
{
    held = padAt (e.getPosition());
    proc.actions.push ({ Action::padDown, held, -1 });
}

void PadGrid::mouseUp (const juce::MouseEvent&)
{
    if (held >= 0)
        proc.actions.push ({ Action::padUp, held, 0 });
    held = -1;
}

void PadGrid::paint (juce::Graphics& g)
{
    const Config c = proc.readConfig();
    const float w = (float) getWidth() / 8.0f, h = (float) getHeight() / 2.0f;
    for (int p = 0; p < 16; ++p)
    {
        const auto cell = juce::Rectangle<float> ((float) (p % 8) * w, p >= 8 ? 0.0f : h, w, h).reduced (4.0f);
        const bool on = (down >> p) & 1;
        g.setColour (on ? colours::accent : colours::panel2);
        g.fillRoundedRectangle (cell, 7.0f);
        g.setColour (on ? colours::accent : colours::accent.withAlpha (0.35f));
        g.drawRoundedRectangle (cell, 7.0f, 1.0f);
        g.setColour (on ? juce::Colour (0xff06241c) : colours::text);
        g.setFont (font (12.0f, true));
        g.drawText (juce::String::fromUTF8 (noteName (padNote (c.key, c.scale, c.octave, p)).c_str()), cell.withTrimmedBottom (14.0f), juce::Justification::centred);
        g.setColour (on ? juce::Colour (0xff06241c) : colours::dim);
        g.setFont (font (10.0f));
        g.drawText (juce::String::charToString ((juce::juce_wchar) kKeyChars[p]), cell.withTrimmedTop (22.0f), juce::Justification::centred);
    }
}

// ---- editor --------------------------------------------------------------------------------
void DriftEditor::addDial (juce::OwnedArray<Dial>& list, const juce::String& paramId, const juce::String& name)
{
    auto* d = list.add (new Dial());
    d->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    d->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 15);
    d->slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    d->label.setText (name, juce::dontSendNotification);
    d->label.setJustificationType (juce::Justification::centred);
    d->label.setFont (font (11.0f));
    d->label.setColour (juce::Label::textColourId, colours::dim);
    addAndMakeVisible (d->slider);
    addAndMakeVisible (d->label);
    d->attachment = std::make_unique<APVTS::SliderAttachment> (proc.apvts, paramId, d->slider);
}

void DriftEditor::addCombo (const juce::String& paramId, const juce::String& name)
{
    auto* row = rows.add (new Row());
    auto box = std::make_unique<juce::ComboBox>();
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (paramId)))
        box->addItemList (choice->choices, 1);
    row->combo = std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, paramId, *box);
    row->control = std::move (box);
    row->label.setText (name, juce::dontSendNotification);
}

void DriftEditor::addBar (const juce::String& paramId, const juce::String& name)
{
    auto* row = rows.add (new Row());
    auto bar = std::make_unique<juce::Slider> (juce::Slider::LinearBar, juce::Slider::TextBoxLeft);
    row->slider = std::make_unique<APVTS::SliderAttachment> (proc.apvts, paramId, *bar);
    row->control = std::move (bar);
    row->label.setText (name, juce::dontSendNotification);
}

void DriftEditor::addToggle (const juce::String& paramId, const juce::String& name)
{
    auto* row = rows.add (new Row());
    auto toggle = std::make_unique<juce::ToggleButton>();
    row->button = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, paramId, *toggle);
    row->control = std::move (toggle);
    row->label.setText (name, juce::dontSendNotification);
}

DriftEditor::DriftEditor (DriftProcessor& p) : AudioProcessorEditor (p), proc (p), stage (p), pads (p)
{
    look.setColourScheme ({ colours::bg, colours::panel2, colours::panel, colours::line, colours::text,
                            colours::panel2, colours::text, colours::accent, colours::text });
    look.setColour (juce::Slider::rotarySliderFillColourId, colours::accent);
    look.setColour (juce::Slider::thumbColourId, colours::accent);
    look.setColour (juce::Slider::trackColourId, colours::accent.withAlpha (0.45f));
    look.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    look.setColour (juce::TextButton::buttonOnColourId, colours::accent2);
    look.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff2b1300));
    setLookAndFeel (&look);

    addAndMakeVisible (stage);
    addAndMakeVisible (pads);

    display.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain)));
    display.setColour (juce::Label::backgroundColourId, juce::Colour (0xff050607));
    display.setColour (juce::Label::textColourId, colours::accent);
    display.setColour (juce::Label::outlineColourId, colours::line);
    display.setJustificationType (juce::Justification::topLeft);
    display.setBorderSize ({ 8, 10, 8, 10 });
    addAndMakeVisible (display);

    status.setFont (font (12.0f));
    status.setColour (juce::Label::textColourId, colours::dim);
    status.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (status);
    info.setFont (font (11.0f));
    info.setColour (juce::Label::textColourId, colours::dim);
    info.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (info);

    cameraButton.onClick = [this] {
        if (proc.camera.getState() == CameraTracker::State::off)
            proc.camera.start();
        else
            proc.camera.stop();
    };
    browserButton.onClick = [this] { juce::URL (proc.link->getUrl()).launchInDefaultBrowser(); };
    browserButton.setEnabled (proc.link->getPort() != 0 && proc.link->hasTrackerFiles());
    addAndMakeVisible (cameraButton);
    addAndMakeVisible (browserButton);

    for (int i = 0; i < 8; ++i)
        addDial (knobs, "knob" + juce::String (i + 1), "CC " + juce::String (20 + i));
    const char* synthIds[8] = { "volume", "attack", "release", "cutoff", "resonance", "delayMix", "delayTime", "pressDepth" };
    const char* synthNames[8] = { "Volume", "Attack", "Release", "Cutoff", "Reso", "Delay", "Time", "Press>Filter" };
    for (int i = 0; i < 8; ++i)
    {
        addDial (synthDials, synthIds[i], synthNames[i]);
        synthDials.getLast()->slider.setSliderStyle (juce::Slider::LinearBar);
        synthDials.getLast()->label.setJustificationType (juce::Justification::centredLeft);
    }

    for (int i = 0; i < 8; ++i)
    {
        auto* b = buttons.add (new juce::TextButton (juce::String::charToString ((juce::juce_wchar) kKeyChars[16 + i])));
        b->setClickingTogglesState (true);
        b->setTooltip ("Button " + juce::String (i + 1) + " (CC " + juce::String (102 + i) + ")");
        addAndMakeVisible (b);
        buttonAttachments.add (new APVTS::ButtonAttachment (proc.apvts, "button" + juce::String (i + 1), *b));
    }
    for (int i = 0; i < 6; ++i)
    {
        auto* b = presets.add (new juce::TextButton (juce::String (i + 1)));
        b->setTooltip (kPresets[i].name);
        b->setColour (juce::TextButton::buttonOnColourId, colours::accent);
        b->onClick = [this, i] { proc.choosePreset (i); };
        addAndMakeVisible (b);
    }

    addCombo ("mode", "Mode");
    addBar ("regions", "Regions");
    addCombo ("key", "Key");
    addCombo ("scale", "Scale");
    addBar ("octave", "Octave");
    addCombo ("twoHand", "Second hand");
    addBar ("ceiling", "Field ceiling");
    addCombo ("output", "MIDI out");
    addBar ("channel", "Channel");
    addBar ("swayBend", "Sway bend (MPE)");
    addCombo ("buttonMode", "Buttons");
    addBar ("padVel", "Pad velocity");
    addCombo ("controller", "MIDI in map");
    addToggle ("ctrlLink", "Controller link");
    addToggle ("synthOn", "Built-in synth");
    for (auto* row : rows)
    {
        row->label.setFont (font (12.0f));
        row->label.setColour (juce::Label::textColourId, colours::dim);
        addAndMakeVisible (row->label);
        addAndMakeVisible (*row->control);
    }

    setWantsKeyboardFocus (true);
    setSize (960, 700);
    startTimerHz (30);
}

DriftEditor::~DriftEditor()
{
    stopTimer();
    for (int i = 0; i < 24; ++i)
        if (keysDown[i])
            proc.actions.push ({ Action::keyUp, i, 0 });
    setLookAndFeel (nullptr);
}

void DriftEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);
    g.setColour (colours::text);
    g.setFont (font (17.0f, true));
    g.drawText ("D R I F T", 14, 8, 120, 24, juce::Justification::centredLeft);
    g.setColour (colours::dim);
    g.setFont (font (10.0f));
    const int left = getWidth() - 262 - 24;
    g.drawText ("KNOBS", 252, 338, 100, 12, juce::Justification::centredLeft);
    g.drawText (juce::String::fromUTF8 ("PADS  \xc2\xb7  Q\xe2\x80\x93P upper, A\xe2\x80\x93; lower"), 14, 440, 300, 12, juce::Justification::centredLeft);
    g.drawText ("BUTTONS", 14, 562, 100, 12, juce::Justification::centredLeft);
    g.drawText (juce::String::fromUTF8 ("PRESETS  \xc2\xb7  1\xe2\x80\x93" "6"), left - 252, 562, 252, 12, juce::Justification::centredLeft);
    g.drawText ("SYNTH", 14, 622, 100, 12, juce::Justification::centredLeft);
}

void DriftEditor::resized()
{
    const int right = 262, margin = 12;
    const int leftW = getWidth() - right - margin * 3;

    browserButton.setBounds (140, 8, 150, 24);
    cameraButton.setBounds (296, 8, 110, 24);
    status.setBounds (412, 8, getWidth() - 412 - margin, 24);

    stage.setBounds (margin, 42, leftW, 288);
    display.setBounds (margin, 352, 230, 80);
    const int knobW = (leftW - 240) / 8;
    for (int i = 0; i < knobs.size(); ++i)
    {
        knobs[i]->slider.setBounds (margin + 240 + i * knobW, 350, knobW, 66);
        knobs[i]->label.setBounds (margin + 240 + i * knobW, 416, knobW, 14);
    }
    pads.setBounds (margin - 4, 454, leftW + 8, 104);

    const int presetW = 34, presetsW = 6 * (presetW + 6);
    const int buttonW = (leftW - presetsW - 16) / 8;
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setBounds (margin + i * buttonW, 578, buttonW - 6, 30);
    for (int i = 0; i < presets.size(); ++i)
        presets[i]->setBounds (margin + leftW - presetsW + i * (presetW + 6) + 6, 578, presetW, 30);

    const int dialW = leftW / 8;
    for (int i = 0; i < synthDials.size(); ++i)
    {
        synthDials[i]->label.setBounds (margin + i * dialW, 636, dialW - 8, 14);
        synthDials[i]->slider.setBounds (margin + i * dialW, 652, dialW - 8, 22);
    }

    int y = 42;
    const int x = getWidth() - right - margin;
    for (auto* row : rows)
    {
        row->label.setBounds (x, y, 104, 24);
        row->control->setBounds (x + 106, y, right - 106, 24);
        y += 29;
    }
    info.setBounds (x, y + 6, right, getHeight() - y - 12);
}

bool DriftEditor::keyPressed (const juce::KeyPress& key)
{
    const int code = key.getKeyCode();
    if (code >= '1' && code <= '6' && ! key.getModifiers().isAnyModifierKeyDown())
    {
        proc.choosePreset (code - '1');
        return true;
    }
    if (code == juce::KeyPress::escapeKey)
    {
        proc.actions.push ({ Action::panic, 0, 0 });
        return true;
    }
    for (char c : kKeyChars) // swallow our keys so the host does not also act on them
        if (code == c || code == juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) c))
            return ! key.getModifiers().isCommandDown();
    return false;
}

void DriftEditor::pollKeys()
{
    const bool focused = hasKeyboardFocus (true) && ! juce::ModifierKeys::currentModifiers.isCommandDown();
    for (int i = 0; i < 24; ++i)
    {
        const bool down = focused && juce::KeyPress::isKeyCurrentlyDown (kKeyChars[i]);
        if (down != keysDown[i])
        {
            keysDown[i] = down;
            proc.actions.push ({ down ? Action::keyDown : Action::keyUp, i, 0 });
        }
    }
}

void DriftEditor::timerCallback()
{
    pollKeys();
    const Snapshot snap = proc.snapshot.read();
    stage.snap = snap;
    stage.tick();
    if (pads.down != snap.padsDown)
    {
        pads.down = snap.padsDown;
        pads.repaint();
    }

    const Config c = proc.readConfig();
    const int preset = proc.currentPreset();
    for (int i = 0; i < presets.size(); ++i)
        presets[i]->setToggleState (i == preset, juce::dontSendNotification);

    static const char* modes[3] = { "notes", "chords", "mod" };
    juce::String text;
    text << (preset + 1) << juce::String::fromUTF8 (" \xc2\xb7 ") << kPresets[juce::jlimit (0, 5, preset)].name << "\n"
         << juce::String::fromUTF8 (kNoteNames[c.key]) << " " << juce::String (kScales[c.scale].name).toLowerCase() << juce::String::fromUTF8 (" \xc2\xb7 oct ")
         << c.octave << juce::String::fromUTF8 (" \xc2\xb7 ") << c.regions << " " << modes[(int) c.mode] << (c.output == Output::mpe ? " MPE" : "") << "\n"
         << "press " << juce::String (snap.press).paddedLeft (' ', 3) << "  pulse " << juce::String (snap.pulse).paddedLeft (' ', 3)
         << "  sway " << juce::String (snap.sway).paddedLeft (' ', 3) << "\n"
         << juce::String::fromUTF8 (snap.lastEvent);
    display.setText (text, juce::dontSendNotification);

    const auto camState = proc.camera.getState();
    cameraButton.setButtonText (camState == CameraTracker::State::off ? "Start camera" : "Stop camera");
    juce::String s = proc.trackerStatus();
    if (camState != CameraTracker::State::off && camState != CameraTracker::State::running)
        s = juce::String::fromUTF8 (proc.camera.getStatusText().c_str());
    status.setText (s, juce::dontSendNotification);

    juce::String i;
    const auto linked = proc.controllers->getLinkedNames();
    i << "Linked: " << (linked.isEmpty() ? juce::String ("no controller found") : linked)
      << (proc.controllers->isPushConnected() ? juce::String::fromUTF8 ("\nPress User on Push to play Drift from it") : juce::String())
      << "\nBrowser tracker: " << (proc.link->getPort() != 0 ? proc.link->getUrl() : juce::String ("unavailable"))
      << (proc.link->hasTrackerFiles() ? "" : "\n(tracker files missing from the plug-in bundle)")
      << "\nVoices: " << snap.voices;
    info.setText (i, juce::dontSendNotification);
}
} // namespace drift
