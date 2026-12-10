#pragma once

// FH Visuals Engine: Schlagzeug-Treffer (Kick, Snare/Clap, Hi-Hat) und Ton-Einsätze, getrennt vom Rest der Musik.
// Übernommen aus der gemessenen Erkennung des FH Viewer (Features.cpp, "Impacts nur vom Schlagzeug"):
//   - Zuwachs je FFT-Bin gegenüber dem Maximum der letzten zwei Analysen und der Nachbar-Bins: gehaltene Töne, Vibrato,
//     Anschwellen (Flächen, Gesang) ergeben keinen Zuwachs.
//   - Ein Schlag füllt sein Band als Fläche (Median/Mittel des Zuwachses hoch), ein neuer Ton hebt nur seine Obertöne
//     (Kamm, Median ~0) → Ton-Einsatz statt Schlag.
//   - Snare = breiter Zuwachs in Mitten und Höhen zugleich, Hi-Hat/Becken = nur Höhen.
//   - Kick = Tiefton-Hüllkurve (4-ms-Blöcke) springt über das Lauteste der letzten ~110 ms. Ein Basston setzt auch so
//     ein, klingt aber nicht ab: offline wird vorausgeschaut (setFuture), live zählt ohne Anschlag nur ein deutlicher
//     Sprung, und ein Einsatz, der stehen bleibt, sperrt klicklose Einsätze für 2,5 s.
// Wird in festen Abständen (hier alle 1024 Samples) mit dem Fenster der letzten fftSize Samples aufgerufen.

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>

namespace fhvis
{
    class DrumDetector
    {
    public:
        static constexpr int fftOrder = 11, fftSize = 1 << fftOrder;
        static constexpr double futureSeconds = 0.16;

        struct Hits
        {
            bool kick = false, snare = false, hat = false;   // Schlagzeug-Treffer in diesem Schritt
            bool snareBody = false;   // Snare/Clap-Klang, auch wenn er mit einem Kick zusammenfällt (ein Impact)
            bool tone = false;                               // ein Ton setzt ein (Synth, Gesang, Bass mit Obertönen)
        };

        void prepare (double sampleRate);
        void reset();

        /** Offline: Mono-Samples direkt nach dem nächsten Fenster (~160 ms). Gilt für einen Aufruf. */
        void setFuture (const float* mono, int numSamples)   { future.assign (mono, mono + std::max (0, numSamples)); }

        /** window = fftSize Mono-Samples (älteste zuerst), newSamples = davon neu seit dem letzten Aufruf. */
        Hits update (const float* window, float dt, int newSamples, float gain);

    private:
        struct BandRise { float sum = 0.0f, total = 0.0f, flatness = 0.0f, overFloor = 0.0f; };
        BandRise bandRise (double fromHz, double toHz, float averagePower);
        bool pushLowBlock (float rms, float& peak, float& before);

        struct LowFilter
        {
            float lp1 = 0.0f, lp2 = 0.0f, lp3 = 0.0f, lp4 = 0.0f, hp = 0.0f, hpIn = 0.0f;
            float process (float x, float lpCoeff, float hpCoeff)
            {
                lp1 += lpCoeff * (x - lp1);
                lp2 += lpCoeff * (lp1 - lp2);
                lp3 += lpCoeff * (lp2 - lp3);
                lp4 += lpCoeff * (lp3 - lp4);
                hp = hpCoeff * (hp + lp4 - hpIn);
                hpIn = lp4;
                return hp;
            }
        };

        double sampleRate = 48000.0;
        juce::dsp::FFT fft { fftOrder };
        std::vector<float> hann;
        std::array<float, 2 * fftSize> work {};
        static constexpr int specBins = fftSize / 2;
        std::array<float, specBins> power {}, prev1 {}, prev2 {}, rise {};
        std::vector<float> scratch;
        float avgMidPower = 0.0f, avgHighPower = 0.0f, avgAllPower = 0.0f;
        float sinceKick = 1.0f, sinceSnare = 1.0f, sinceHat = 1.0f, sinceMidHit = 1.0f, sinceHighHit = 1.0f, sinceTonal = 1.0f;

        LowFilter lowFilter;
        float lpCoeff = 0.02f, hpCoeff = 0.996f;
        int blockSize = 192, blockFill = 0;
        float blockSum = 0.0f;
        static constexpr int numBlocks = 40;
        std::array<float, numBlocks> blocks {};
        float pendingPeak = 0.0f, pendingBefore = 0.0f, pendingAge = -1.0f, bassPenalty = 0.0f;
        float sinceWeakLow = 1.0f, weakPeak = 0.0f, weakBefore = 0.0f;
        int heldKick = 0;
        int bodyAge = -1;          // Snare-Körper: Anschlag vor bodyAge Schritten, prüfen ob er nachklingt
        float bodyPower = 0.0f, bodyFloor = 0.0f, lastBodyTotal = 0.0f;
        std::vector<float> future;
    };
}
