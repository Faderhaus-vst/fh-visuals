#pragma once

// FH Visuals: Testsignal wie ein kurzer Club-Track (124 BPM, deterministisch).
//   0–4 s    Kick auf jedem Schlag, Offbeat-Hats, Bass, Akkordfläche
//   4–6 s    Breakdown: kein Kick, Fläche schwillt an, Riser
//   6–10 s   Drop: Kick + Clap auf 2/4 + Bass, Hats in Sechzehnteln, Synth-Melodie (Pluck in Achteln)
// Für Bilder/Videos zum Prüfen der Szenen und für die Tests. parts wählt Stems: nur Schlagzeug, nur Synth (Fläche,
// Melodie, Riser), nur Bass oder Mischungen - damit lässt sich prüfen, dass nur das Schlagzeug Impacts auslöst.

#include <juce_audio_basics/juce_audio_basics.h>
#include <cmath>

namespace fhvis::test
{
    constexpr double bpm = 124.0;
    enum Parts { drums = 1, bass = 2, synth = 4, all = 7 };

    inline juce::AudioBuffer<float> track (double seconds, double sampleRate, float level = 0.55f, int parts = all)
    {
        const int n = juce::jmax (1, (int) (seconds * sampleRate));
        juce::AudioBuffer<float> b (2, n);
        b.clear();
        uint32_t rngState = 22222u;
        auto noise = [&rngState]() { rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5; return (float) (rngState >> 8) / 8388608.0f - 1.0f; };
        const double beat = 60.0 / bpm;
        const double twoPi = juce::MathConstants<double>::twoPi;
        const double bassNotes[] { 43.65, 43.65, 51.91, 38.89 };          // F1 F1 Ab1 Eb1
        const double chords[][4] { { 174.61, 207.65, 261.63, 311.13 }, { 174.61, 207.65, 261.63, 311.13 },
                                   { 207.65, 261.63, 311.13, 392.00 }, { 155.56, 196.00, 233.08, 311.13 } };
        double kickPhase = 0.0, bassPhase = 0.0, sub = 0.0, padPhase[4][3] {};
        float hatLp = 0.0f, bassLp = 0.0f, padLp[2] {}, leadLp = 0.0f;
        double leadPhase = 0.0, leadPhase2 = 0.0;
        const int leadNotes[] { 72, 75, 79, 77, 75, 72, 70, 72,  72, 75, 79, 82, 80, 79, 75, 77 };   // C5 Eb5 G5 …
        auto* l = b.getWritePointer (0);
        auto* r = b.getWritePointer (1);

        for (int i = 0; i < n; ++i)
        {
            const double t = i / sampleRate;
            const double loopT = std::fmod (t, 10.0);
            const bool breakdown = loopT >= 4.0 && loopT < 6.0;
            const bool drop = loopT >= 6.0;
            const double inBeat = std::fmod (t, beat);
            const int beatIndex = (int) (t / beat);
            const int bar = (beatIndex / 4) % 4;

            float kick = 0.0f;
            if (! breakdown)
            {
                const double kf = 48.0 + 110.0 * std::exp (-inBeat * 32.0);
                kickPhase += twoPi * kf / sampleRate;
                kick = (float) (std::sin (kickPhase) * std::exp (-inBeat * 7.5) + 0.25 * std::exp (-inBeat * 400.0) * noise());
            }

            float clap = 0.0f;
            if (drop && beatIndex % 2 == 1)
                clap = noise() * (float) (0.5 * (std::exp (-inBeat * 22.0) + 0.6 * std::exp (-std::abs (inBeat - 0.012) * 300.0)));

            const double hatGrid = drop ? beat * 0.25 : beat * 0.5;
            const double inHat = std::fmod (t + (drop ? 0.0 : beat * 0.5), hatGrid);
            const float nz = noise();
            hatLp += 0.45f * (nz - hatLp);
            const float hat = breakdown ? 0.0f : (nz - hatLp) * (float) ((drop ? 0.13 : 0.2) * std::exp (-inHat * 70.0));

            // Bass: Sägezahn mit Tiefpass, Sidechain-Pumpen
            const double bf = bassNotes[bar] * (drop && (beatIndex % 4 == 3) ? 2.0 : 1.0);
            bassPhase += bf / sampleRate;
            bassPhase -= std::floor (bassPhase);
            sub += twoPi * bf / sampleRate;
            const float saw = (float) (2.0 * bassPhase - 1.0);
            bassLp += (drop ? 0.08f : 0.04f) * (saw - bassLp);
            const float duck = breakdown ? 1.0f : (float) (1.0 - 0.8 * std::exp (-inBeat * 9.0));
            const float bass = (breakdown ? 0.0f : 1.0f) * duck * (0.35f * bassLp + 0.3f * (float) std::sin (sub));

            // Fläche (3 verstimmte Sägezähne pro Ton), im Breakdown lauter und heller
            float pad = 0.0f;
            for (int k = 0; k < 4; ++k)
                for (int d = 0; d < 3; ++d)
                {
                    padPhase[k][d] += chords[bar][k] * (1.0 + (d - 1) * 0.004) / sampleRate;
                    padPhase[k][d] -= std::floor (padPhase[k][d]);
                    pad += (float) (2.0 * padPhase[k][d] - 1.0);
                }
            const float padAmt = breakdown ? (float) (0.05 + 0.05 * (loopT - 4.0)) : 0.035f;
            const float cut = breakdown ? 0.05f + 0.1f * (float) (loopT - 4.0) : 0.06f;
            padLp[0] += cut * (pad - padLp[0]);
            padLp[1] += cut * (padLp[0] - padLp[1]);
            const float padOut = padLp[1] * padAmt * duck;

            // Riser im Breakdown
            const float riser = breakdown ? noise() * (float) (0.02 * std::min (1.0, (loopT - 4.0) / 0.3) + 0.12 * std::pow ((loopT - 4.0) / 2.0, 3.0)) : 0.0f;

            // Synth-Melodie im Drop: Pluck (5 ms Anstieg, Abklingen), Achtel
            float lead = 0.0f;
            if (drop)
            {
                const double eighth = beat * 0.5;
                const int idx = (int) (t / eighth) % 16;
                const double inNote = std::fmod (t, eighth);
                const double hz = 440.0 * std::pow (2.0, (leadNotes[idx] - 69) / 12.0);
                leadPhase += hz / sampleRate;           leadPhase -= std::floor (leadPhase);
                leadPhase2 += hz * 1.006 / sampleRate;  leadPhase2 -= std::floor (leadPhase2);
                const float sq = (leadPhase < 0.5 ? 1.0f : -1.0f) + (float) (2.0 * leadPhase2 - 1.0);
                leadLp += 0.25f * (sq - leadLp);
                const float env = (float) (std::min (1.0, inNote / 0.005) * (0.35 + 0.65 * std::exp (-inNote * 9.0)));
                lead = leadLp * env * 0.09f;
            }

            const float dr = (parts & Parts::drums) ? 1.0f : 0.0f, bs = (parts & Parts::bass) ? 1.0f : 0.0f, sy = (parts & Parts::synth) ? 1.0f : 0.0f;
            const float mono = dr * (0.95f * kick + 0.5f * clap) + bs * bass;
            l[i] = level * (mono + sy * (padOut * 1.1f + riser + lead * 0.9f) + dr * hat * 1.1f);
            r[i] = level * (mono + sy * (padOut * 0.9f - riser * 0.6f + lead * 1.1f) + dr * hat * 0.8f);
        }
        return b;
    }
}
