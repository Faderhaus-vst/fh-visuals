#pragma once

// FH Visuals Engine: Video lesen über Media Foundation (Source Reader, RGB32), in Schleife.
// frameAt (t) liefert das Bild zur Zeit t (Sekunden, läuft über die Videolänge in Schleife). Deterministisch:
// gleiche Zeit → gleiches Bild. Vorwärts wird gelesen, rückwärts/große Sprünge suchen (Seek).

#include <juce_core/juce_core.h>
#include <memory>
#include <vector>

namespace fhvis
{
    class VideoReader
    {
    public:
        VideoReader();
        ~VideoReader();

        bool open (const juce::File&, juce::String& error);
        void close();
        /** true = neues Bild in bgra (w*h*4, Zeilen von oben). false = unverändert / Fehler. */
        bool frameAt (double seconds, std::vector<uint8_t>& bgra, int& w, int& h);
        double duration() const   { return durationSec; }
        int width() const         { return frameW; }
        int height() const        { return frameH; }

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
        double durationSec = 0.0, currentPts = -1.0, nextPts = -1.0;
        int frameW = 0, frameH = 0;
        juce::File file;
        bool readNext (std::vector<uint8_t>& bgra);
        bool seek (double seconds);
    };
}
