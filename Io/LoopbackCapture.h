#pragma once

// FH Visuals: System-Audio mitschneiden (WASAPI Loopback) – was ein Wiedergabegerät gerade abspielt
// (DJ-Software, Browser, Player). Eigener Thread; Samples gehen als Stereo-Float an einen Rückruf.

#include <juce_core/juce_core.h>
#include <functional>
#include <memory>

namespace fhvis
{
    class LoopbackCapture
    {
    public:
        struct Device { juce::String id, name; bool isDefault = false; };

        /** Wiedergabegeräte (Loopback-fähig). */
        static std::vector<Device> listDevices();

        LoopbackCapture();
        ~LoopbackCapture();

        /** deviceId leer = Standard-Wiedergabegerät. Rückruf auf dem Aufnahme-Thread: (links, rechts, n, Abtastrate). */
        using Callback = std::function<void (const float*, const float*, int, double)>;
        bool start (const juce::String& deviceId, Callback, juce::String& error);
        void stop();
        bool isRunning() const;
        double sampleRate() const   { return rate; }

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
        double rate = 48000.0;
    };
}
