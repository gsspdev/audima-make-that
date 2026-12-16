// A tiny HTTP + WebSocket server bound to 127.0.0.1. It serves the browser hand tracker
// (MediaPipe) from the plug-in bundle and receives the hand positions it sends back.
#pragma once

#include "Shared.h"

#include <juce_core/juce_core.h>

#include <functional>

namespace drift
{
class HandLink : private juce::Thread
{
public:
    /** `root` is the folder holding the tracker page; `state` returns JSON for the page to draw. */
    HandLink (HandHub& hub, juce::File root, std::function<juce::String()> state);
    ~HandLink() override;

    /** 0 if no port could be opened. */
    int getPort() const { return port; }
    int getClientCount() const { return wsClients.load(); }
    juce::String getUrl() const { return "http://127.0.0.1:" + juce::String (port) + "/"; }
    bool hasTrackerFiles() const { return root.getChildFile ("index.html").existsAsFile(); }

private:
    class Client;
    void run() override;

    HandHub& hub;
    juce::File root;
    std::function<juce::String()> state;
    juce::StreamingSocket listener;
    juce::OwnedArray<Client> clients;
    std::atomic<int> wsClients { 0 };
    int port = 0;
};
} // namespace drift
