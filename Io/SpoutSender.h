#pragma once

// FH Visuals: Bild an andere Programme schicken (OBS, Resolume, TouchDesigner …) nach dem Spout-Protokoll.
//
// Eigene Umsetzung des offenen Spout-Austauschs (kein Spout-SDK eingebunden): eine DirectX-11-Textur
// (B8G8R8A8, geteilter Handle) wird über WGL_NV_DX_interop aus OpenGL beschrieben; Name, Größe und Handle stehen im
// gemeinsamen Speicher "<Sendername>", die Senderliste in "SpoutSenderNames", der aktive Sender in
// "ActiveSenderName". Zugriffs-Mutex "<Sendername>_SpoutAccessMutex".
//
// Alle Aufrufe auf dem GL-Thread mit aktuellem Kontext.

#include <juce_core/juce_core.h>
#include <memory>

namespace fhvis
{
    class SpoutSender
    {
    public:
        SpoutSender();
        ~SpoutSender();

        /** Sender anlegen/aktualisieren. false + error(), z.B. ohne NV_DX_interop. */
        bool send (unsigned int glTexture, unsigned int glReadFbo, int width, int height, const juce::String& name);
        void stop();
        bool isActive() const;
        const juce::String& error() const   { return lastError; }
        juce::String senderName() const     { return currentName; }

        /** Für Tests: einen Sender lesen (Handle öffnen, mittleres Pixel BGRA). */
        struct Probe { bool ok = false; int width = 0, height = 0; uint32_t centre = 0; juce::String error; };
        static Probe probe (const juce::String& name);
        static juce::StringArray listSenders();

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
        juce::String lastError, currentName;
    };
}
