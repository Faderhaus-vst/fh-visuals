#pragma once

// FH Visuals Engine: Audio-Merkmale für die Szenen.
//
// FeatureExtractor bekommt Audio (beliebige Blockgrößen) und rechnet in festen Schritten (hop = 512 Samples).
// Das Signal wird in Stems zerlegt, leicht genug für Echtzeit:
//   Schlagzeug  → kick/snare/hat/onset/kickEnv/kickCount. NUR echte Schlagzeug-Treffer (DrumDetector, Ansatz aus dem
//                 FH Viewer): ohne Schlagzeug keine Impacts, auch nicht von Synth-Anschlägen, Basstönen oder Gesang.
//   Bass        → bass: harmonischer Anteil 30–150 Hz (Kick-Anschläge herausgefiltert).
//   Synth/Melodie/Gesang → spectrum/bands/mid/high/tonal: harmonischer Anteil (HPSS: Median über die Zeit gegen Median
//                 über die Frequenz), dazu Tonhöhe: chroma, pitchHue (Quintenzirkel), pitchAmt, pitchHeight, note
//                 (Ton-Einsätze).
// Eine automatische Pegelanpassung (AGC) sorgt dafür, dass leise und laute Titel ähnlich stark wirken. Alles hängt nur
// von den Samples ab: gleiche Samples → gleiche Merkmale (deterministisch). Offline (Video) kann der Extractor das
// ganze Audio sehen (setOfflineAudio): dann schaut die Kick-Erkennung 160 ms voraus und trennt Kick und Basston genauer.
//
// BeatClock liefert die Phase im Schlag/Takt aus Host-Position (PPQ), fester BPM oder Tap-Tempo.

#include <juce_dsp/juce_dsp.h>
#include "DrumDetector.h"
#include <array>
#include <vector>

namespace fhvis
{
    struct AudioFeatures
    {
        static constexpr int numBins = 128, numBands = 8, waveLength = 128;

        // Synth/Melodie/Bass (harmonischer Anteil)
        std::array<float, numBins> spectrum {};   // 0..1 (geglättet), harmonisch
        std::array<float, numBands> bands {};     // 0..1, harmonisch
        std::array<float, waveLength> wave {};    // -1..1 (normiert), ganze Mischung
        float bass = 0.0f, mid = 0.0f, high = 0.0f;   // Bass-Stem, Synth-Mitten, Synth-Höhen 0..1
        float tonal = 0.0f;      // Stärke von Synth/Melodie/Gesang 0..1
        float note = 0.0f;       // springt bei einem Ton-Einsatz auf 1, fällt in ~0,3 s ab
        int noteCount = 0;
        std::array<float, 12> chroma {};   // Tonklassen C..H, Summe 1 (geglättet)
        float pitchHue = 0.0f;   // Tonart/Akkord als Farbton 0..1 (Quintenzirkel, benachbarte Tonarten = ähnliche Farbe)
        float pitchAmt = 0.0f;   // wie eindeutig (0 = kein Ton / Geräusch)
        float pitchX = 0.0f, pitchY = 0.0f;   // pitchHue als Vektor · pitchAmt (stetig, für Farbversatz)
        float pitchHeight = 0.0f;   // Tonhöhe (Schwerpunkt der Töne 120 Hz..5 kHz) 0..1

        // Schlagzeug (nur echte Treffer)
        float kick = 0.0f;       // Impact: springt bei Kick oder Snare/Clap auf 1, fällt in ~0,2 s ab
        float kickEnv = 0.0f;    // weicher Schlagzeug-Puls 0..1
        float snare = 0.0f, hat = 0.0f;   // Hüllkurven Snare/Clap, Hi-Hat/Becken
        float onset = 0.0f;      // alle Schlagzeug-Anschläge inkl. Hi-Hats 0..1, fällt schnell ab
        float drums = 0.0f;      // Schlagzeug-Aktivität 0..1 (geglättet)
        int kickCount = 0;       // Zahl der Impacts (Kick + Snare) seit reset (für Wechsel/Zufall)
        int drumKickCount = 0;   // nur Kicks

        float loudness = 0.0f;   // 0..1 (nach AGC), ganze Mischung

        // Takt (aus BeatClock)
        float beatPhase = 0.0f;  // 0..1 im Schlag
        float barPhase = 0.0f;   // 0..1 im Takt (4/4)
        double beatPosition = 0.0;   // Schläge seit Start
        float bpm = 120.0f;

        /** Linear zwischen zwei Merkmalssätzen (Überblendung, Glättung). */
        static AudioFeatures lerp (const AudioFeatures& a, const AudioFeatures& b, float t);
    };

    class FeatureExtractor
    {
    public:
        static constexpr int fftOrder = 11, fftSize = 1 << fftOrder, hop = 512;

        FeatureExtractor();
        void prepare (double sampleRate);
        void reset();

        /** Audio anhängen (Mono-Summe wird gebildet). Rechnet für jeden vollen Hop einen Schritt. */
        void push (const float* left, const float* right, int numSamples);

        /** Offline: das ganze Audio (ab Sample 0 = erstes push nach reset). Erlaubt 160 ms Vorausschau. nullptr = live. */
        void setOfflineAudio (const float* left, const float* right, int64_t numSamples)   { offL = left; offR = right != nullptr ? right : left; offN = left != nullptr ? numSamples : 0; }

        const AudioFeatures& current() const   { return feats; }
        int64_t samplesConsumed() const        { return totalSamples; }
        double getSampleRate() const           { return sampleRate; }

    private:
        void analyseHop();

        double sampleRate = 48000.0;
        juce::dsp::FFT fft { fftOrder };
        std::vector<float> ring, window, fftData;
        int ringPos = 0, hopFill = 0;
        int64_t totalSamples = 0;

        // Bass-Pfad im Zeitbereich (für genaue Kick-Zeitpunkte)
        juce::dsp::IIR::Filter<float> lowA, lowB;
        float lowEnvFast = 0.0f, lowEnvSlow = 0.0f, lowPeakHold = 0.0f;
        float kickCooldown = 0.0f;
        float fluxMean = 0.0f, fluxVar = 0.0f;
        std::array<float, AudioFeatures::numBins> prevMag {}, rawMag {};
        std::array<int, AudioFeatures::numBins + 1> binEdges {};
        float agcPeak = 1e-3f, agcLow = 1e-3f;
        float lastLowFlux = 0.0f;
        // Stems
        static constexpr int histLen = 15;   // ~160 ms bei 48 kHz: Median über die Zeit = gehaltene Töne
        std::array<std::array<float, AudioFeatures::numBins>, histLen> hist {};
        int histPos = 0;
        std::vector<int> fftToBin;
        DrumDetector drumDet;
        int drumHop = 0;
        std::vector<float> drumWindow, futureBuf;
        const float* offL = nullptr; const float* offR = nullptr; int64_t offN = 0;
        float chromaX = 0.0f, chromaY = 0.0f, chromaW = 0.0f;
        std::vector<float> waveRing;
        int waveRingPos = 0;
        AudioFeatures feats;
    };

    class BeatClock
    {
    public:
        enum class Source { host, bpm, tap };

        void setSource (Source s)       { source = s; }
        void setBpm (double b)          { bpm = juce::jlimit (40.0, 240.0, b); }
        double getBpm() const           { return bpm; }
        /** Host-Position (Viertel seit Songbeginn) zur Zeit t (Sekunden der Engine-Uhr). */
        void setHostPosition (double ppq, double hostBpm, double atTime, bool playing);
        /** Tap: Zeitpunkt eines Tipps (Sekunden). Ab 2 Tipps wird das Tempo übernommen und die Phase ausgerichtet. */
        void tap (double atTime);
        /** Phase auf den nächsten Schlag ausrichten (Nudge/Sync). */
        void resync (double atTime)     { anchorTime = atTime; anchorBeat = std::floor (beatsAt (atTime) + 0.5); }
        double beatsAt (double time) const;
        void fill (AudioFeatures&, double time) const;
        void reset()                    { anchorTime = 0.0; anchorBeat = 0.0; taps.clear(); }

    private:
        Source source = Source::bpm;
        double bpm = 120.0;
        double anchorTime = 0.0, anchorBeat = 0.0;
        double hostPpq = 0.0, hostTime = 0.0, hostBpm = 120.0;
        bool hostPlaying = false;
        std::vector<double> taps;
    };
}
