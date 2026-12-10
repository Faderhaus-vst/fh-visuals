#pragma once

// FH Viewer: MP4-Datei (H.264 + AAC) über Windows Media Foundation (Sink Writer), ohne ffmpeg.
//
//   open (datei, optionen)      Videostrom H.264 High Profile, Eingabe NV12 (Umrechnung aus BGRA hier, BT.709,
//                               begrenzter Bereich); Audiostrom AAC 192 kbit/s, Eingabe PCM 16 bit, 44,1 oder 48 kHz.
//   writeFrame (bgra)           ein Bild (Zeitstempel = Bildnummer / fps)
//   writeAudio (kanäle, n)      Audio fortlaufend (Zeitstempel aus der Sample-Zahl)
//   finish()                    Datei abschließen (moov-Atom). Ohne finish ist die Datei unbrauchbar.
//
// Alle Aufrufe auf einem Thread (COM wird dort mit CoInitializeEx initialisiert).

#include <juce_core/juce_core.h>
#include <memory>

class Mp4Writer
{
public:
    struct Options
    {
        int width = 1920, height = 1080, fps = 30;
        int videoBitrate = 0;          // 0 = nach Auflösung/fps (YouTube-Empfehlung)
        int sampleRate = 48000;        // 44100 oder 48000
        int channels = 2;
        int audioBytesPerSecond = 24000;   // 192 kbit/s
    };

    Mp4Writer();
    ~Mp4Writer();

    bool open (const juce::File&, const Options&);
    bool writeFrame (const uint8_t* bgra, int strideBytes);
    bool writeAudio (const float* const* channels, int numChannels, int numSamples);
    bool finish();
    void abort();   // ohne Abschluss schließen (Datei danach löschen)

    const juce::String& error() const   { return lastError; }
    int64_t framesWritten() const       { return frames; }

    /** Für Tests: Dauer (s), Bildgröße, Bildrate und ob es eine Tonspur gibt, über den Media Foundation Source Reader. */
    struct Probe
    {
        bool ok = false;
        double seconds = 0.0, fps = 0.0;
        int width = 0, height = 0;
        bool hasVideo = false, hasAudio = false;
        juce::String videoCodec, audioCodec, error;
    };
    static Probe probe (const juce::File&);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    juce::String lastError;
    int64_t frames = 0, audioSamples = 0;
    Options options;
};
