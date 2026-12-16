// Direct links to hardware controllers, independent of the host's MIDI routing.
//
//  * Ableton Push 2 / 3 over its User Port: reads the pads, encoders and buttons while Push
//    is in User mode and lights its LEDs to show the instrument's layout. Live keeps using
//    Push's Live Port, so both work side by side.
//  * Control changes from an Arturia MiniLab 3 and a Novation Launch Control XL 3. A VST3
//    cannot receive control changes from the host's track, so knobs, faders and CC buttons
//    are read here. Notes (MiniLab keys and pads) still arrive through the track.
#pragma once

#include "Shared.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>

#include <functional>

namespace drift
{
inline bool isPushUserPort (const juce::String& n) { return n.containsIgnoreCase ("Push") && n.containsIgnoreCase ("User"); }
inline bool isMiniLab3Port (const juce::String& n)
{
    return n.containsIgnoreCase ("Minilab") && n.containsIgnoreCase ("MIDI") && ! n.containsIgnoreCase ("DIN");
}
inline bool isLcxl3Port (const juce::String& n)
{
    return (n.containsIgnoreCase ("LCXL") || n.containsIgnoreCase ("Launch Control XL"))
           && ! n.containsIgnoreCase ("DAW") && ! n.containsIgnoreCase ("DIN");
}

class ControllerLinks : private juce::Timer
{
public:
    ControllerLinks (std::function<void (const Action&)> onAction, std::function<SurfaceState()> getState)
        : action (std::move (onAction)), state (std::move (getState))
    {
        startTimerHz (20);
    }

    ~ControllerLinks() override
    {
        stopTimer();
        disconnectAll();
    }

    void setEnabled (bool shouldBeEnabled)
    {
        if (enabled.exchange (shouldBeEnabled) != shouldBeEnabled && ! shouldBeEnabled)
            disconnectAll();
    }

    bool isPushConnected() const { return pushConnected.load(); }

    /** Names of the linked controllers, comma separated ("" if none). */
    juce::String getLinkedNames() const
    {
        const juce::ScopedLock sl (nameLock);
        return names;
    }

private:
    /** One open input. ccOnly links leave notes to the host's track. */
    struct Link : juce::MidiInputCallback
    {
        ControllerLinks& owner;
        Profile profile;
        bool ccOnly;
        juce::String id, name;
        std::unique_ptr<juce::MidiInput> input;

        Link (ControllerLinks& o, Profile p, bool cc) : owner (o), profile (p), ccOnly (cc) {}

        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override
        {
            if (profile == Profile::pushUser && m.isController() && m.getControllerNumber() == 59)
                owner.forceRefresh = true; // the User button: Push just changed mode
            if (ccOnly && ! m.isController())
                return;
            const Action a = translate (profile, m.getRawData(), m.getRawDataSize());
            if (a.type != Action::none)
                owner.action (a);
        }
    };

    std::function<void (const Action&)> action;
    std::function<SurfaceState()> state;
    juce::OwnedArray<Link> links;
    std::unique_ptr<juce::MidiOutput> pushOutput;
    juce::CriticalSection nameLock;
    juce::String names;
    std::atomic<bool> enabled { true }, pushConnected { false }, forceRefresh { true };
    PushLeds sent;
    int ticks = 0;

    void timerCallback() override
    {
        if (! enabled.load())
            return;
        if (ticks++ % 40 == 0)
            scan();
        if (pushOutput == nullptr)
            return;
        // Push ignores LED messages outside User mode, so repaint everything once a second.
        if (ticks % 20 == 0)
            forceRefresh = true;
        const PushLeds frame = pushLedFrame (state());
        const bool all = forceRefresh.exchange (false);
        for (int i = 0; i < 64; ++i)
            if (all || frame.pads[i] != sent.pads[i])
                pushOutput->sendMessageNow (juce::MidiMessage::noteOn (1, 36 + i, (juce::uint8) frame.pads[i]));
        for (int i = 0; i < 8; ++i)
        {
            if (all || frame.upper[i] != sent.upper[i])
                pushOutput->sendMessageNow (juce::MidiMessage::controllerEvent (1, 102 + i, frame.upper[i]));
            if (all || frame.lower[i] != sent.lower[i])
                pushOutput->sendMessageNow (juce::MidiMessage::controllerEvent (1, 20 + i, frame.lower[i]));
        }
        sent = frame;
    }

    void scan()
    {
        const auto inputs = juce::MidiInput::getAvailableDevices();
        for (int i = links.size(); --i >= 0;)
        {
            bool present = false;
            for (const auto& d : inputs)
                present = present || d.identifier == links[i]->id;
            if (! present)
                close (i);
        }
        for (const auto& d : inputs)
        {
            bool open = false;
            for (auto* link : links)
                open = open || link->id == d.identifier;
            if (open)
                continue;
            if (isPushUserPort (d.name)) connect (d, Profile::pushUser, false);
            else if (isMiniLab3Port (d.name)) connect (d, Profile::miniLab3, true);
            else if (isLcxl3Port (d.name)) connect (d, Profile::launchControlXl3, true);
        }
        juce::StringArray list;
        for (auto* link : links)
            list.add (link->name);
        const juce::ScopedLock sl (nameLock);
        names = list.joinIntoString (", ");
    }

    void connect (const juce::MidiDeviceInfo& device, Profile profile, bool ccOnly)
    {
        std::unique_ptr<juce::MidiOutput> out;
        if (profile == Profile::pushUser)
        {
            for (const auto& o : juce::MidiOutput::getAvailableDevices())
                if (o.name == device.name && out == nullptr)
                    out = juce::MidiOutput::openDevice (o.identifier);
            if (out == nullptr || pushOutput != nullptr)
                return;
        }
        auto link = std::make_unique<Link> (*this, profile, ccOnly);
        link->input = juce::MidiInput::openDevice (device.identifier, link.get());
        if (link->input == nullptr)
            return;
        link->id = device.identifier;
        link->name = device.name;
        link->input->start();
        links.add (link.release());
        if (profile == Profile::pushUser)
        {
            pushOutput = std::move (out);
            forceRefresh = true;
            pushConnected = true;
        }
    }

    void close (int index)
    {
        auto* link = links[index];
        link->input->stop();
        if (link->profile == Profile::pushUser)
        {
            if (pushOutput != nullptr) // leave Push's User-mode surface dark, as we found it
            {
                for (int i = 0; i < 64; ++i)
                    pushOutput->sendMessageNow (juce::MidiMessage::noteOn (1, 36 + i, (juce::uint8) 0));
                for (int i = 0; i < 8; ++i)
                {
                    pushOutput->sendMessageNow (juce::MidiMessage::controllerEvent (1, 102 + i, 0));
                    pushOutput->sendMessageNow (juce::MidiMessage::controllerEvent (1, 20 + i, 0));
                }
            }
            pushOutput.reset();
            pushConnected = false;
        }
        links.remove (index);
    }

    void disconnectAll()
    {
        for (int i = links.size(); --i >= 0;)
            close (i);
        const juce::ScopedLock sl (nameLock);
        names.clear();
    }
};
} // namespace drift
