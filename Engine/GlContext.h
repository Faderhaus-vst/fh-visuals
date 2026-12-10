#pragma once

// FH Visuals Engine: eigener OpenGL-Kontext (Windows/WGL) ohne JUCE-Komponente.
//
// Der Kontext gehört einem Thread (create() und alles Weitere dort). Er kann in sein unsichtbares Fenster oder in jedes
// Fenster zeichnen, dessen Pixelformat mit preparePixelFormat() gesetzt wurde (Vorschau, Ausgabefenster): ein Kontext,
// mehrere Fenster, keine geteilten Objekte nötig.

#include <juce_core/juce_core.h>
#include <memory>

namespace fhvis
{
    class GlContext
    {
    public:
        enum class Profile
        {
            best,        // 4.6 → 4.3 Kompatibilität → 3.3 Core
            core33       // erzwingt 3.3 Core (Test der Rückfallebene ohne Compute)
        };

        GlContext();
        ~GlContext();

        bool create (Profile = Profile::best, bool debug = false);
        void destroy();
        bool isValid() const;
        const juce::String& error() const   { return lastError; }

        /** Kontext auf dem eigenen (unsichtbaren) Fenster aktuell machen. */
        bool makeCurrent();
        /** Kontext auf ein Fenster (HDC) aktuell machen, z.B. zum Präsentieren. */
        bool makeCurrentOn (void* hdc);
        static void swapBuffers (void* hdc);
        void setSwapInterval (int);
        /** Pixelformat eines Fensters passend setzen (einmal pro Fenster, vor makeCurrentOn). */
        static bool preparePixelFormat (void* hdc);

        void* nativeContext() const;   // HGLRC
        void* nativeDc() const;        // HDC des unsichtbaren Fensters

        static void pumpMessages();

    private:
        struct Native;
        std::unique_ptr<Native> native;
        juce::String lastError;
    };
}
