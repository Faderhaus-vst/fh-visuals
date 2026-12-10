#include "AudioFeatures.h"
#include <algorithm>
#include <cmath>

namespace fhvis
{
    AudioFeatures AudioFeatures::lerp (const AudioFeatures& a, const AudioFeatures& b, float t)
    {
        AudioFeatures r = b;
        auto mix = [t] (float x, float y) { return x + (y - x) * t; };
        for (int i = 0; i < numBins; ++i) r.spectrum[(size_t) i] = mix (a.spectrum[(size_t) i], b.spectrum[(size_t) i]);
        for (int i = 0; i < numBands; ++i) r.bands[(size_t) i] = mix (a.bands[(size_t) i], b.bands[(size_t) i]);
        for (int i = 0; i < waveLength; ++i) r.wave[(size_t) i] = mix (a.wave[(size_t) i], b.wave[(size_t) i]);
        for (int i = 0; i < 12; ++i) r.chroma[(size_t) i] = mix (a.chroma[(size_t) i], b.chroma[(size_t) i]);
        r.kick = mix (a.kick, b.kick);
        r.kickEnv = mix (a.kickEnv, b.kickEnv);
        r.snare = mix (a.snare, b.snare);
        r.hat = mix (a.hat, b.hat);
        r.onset = mix (a.onset, b.onset);
        r.drums = mix (a.drums, b.drums);
        r.loudness = mix (a.loudness, b.loudness);
        r.bass = mix (a.bass, b.bass); r.mid = mix (a.mid, b.mid); r.high = mix (a.high, b.high);
        r.tonal = mix (a.tonal, b.tonal);
        r.note = mix (a.note, b.note);
        r.pitchX = mix (a.pitchX, b.pitchX); r.pitchY = mix (a.pitchY, b.pitchY);
        r.pitchAmt = std::sqrt (r.pitchX * r.pitchX + r.pitchY * r.pitchY);
        r.pitchHue = r.pitchAmt > 1e-6f ? (float) (std::atan2 (r.pitchY, r.pitchX) / juce::MathConstants<double>::twoPi) : b.pitchHue;
        if (r.pitchHue < 0.0f) r.pitchHue += 1.0f;
        r.pitchHeight = mix (a.pitchHeight, b.pitchHeight);
        return r;
    }

    FeatureExtractor::FeatureExtractor()
    {
        ring.assign ((size_t) fftSize, 0.0f);
        window.resize ((size_t) fftSize);
        for (int i = 0; i < fftSize; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) fftSize);
        fftData.assign ((size_t) fftSize * 2, 0.0f);
        waveRing.assign (1024, 0.0f);
        drumWindow.assign ((size_t) DrumDetector::fftSize, 0.0f);
        prepare (48000.0);
    }

    void FeatureExtractor::prepare (double sr)
    {
        sampleRate = sr > 0 ? sr : 48000.0;
        auto coeffs = juce::dsp::IIR::Coefficients<float>::makeLowPass (sampleRate, 140.0f, 0.7071f);
        lowA.coefficients = coeffs;
        lowB.coefficients = coeffs;

        // Log-Bänder 30 Hz .. 16 kHz auf FFT-Bins
        const double binHz = sampleRate / fftSize;
        const double lo = 30.0, hi = std::min (16000.0, sampleRate * 0.45);
        for (int i = 0; i <= AudioFeatures::numBins; ++i)
        {
            const double f = lo * std::pow (hi / lo, (double) i / AudioFeatures::numBins);
            binEdges[(size_t) i] = juce::jlimit (1, fftSize / 2 - 1, (int) std::round (f / binHz));
        }
        // FFT-Bin → Log-Band (für die Tonhöhe: harmonische Maske des Bandes)
        fftToBin.assign ((size_t) fftSize / 2, -1);
        for (int b = 0; b < AudioFeatures::numBins; ++b)
            for (int k = binEdges[(size_t) b]; k < std::max (binEdges[(size_t) b] + 1, binEdges[(size_t) b + 1]); ++k)
                fftToBin[(size_t) k] = b;
        drumDet.prepare (sampleRate);
        reset();
    }

    void FeatureExtractor::reset()
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        std::fill (waveRing.begin(), waveRing.end(), 0.0f);
        ringPos = hopFill = waveRingPos = 0;
        totalSamples = 0;
        lowA.reset(); lowB.reset();
        lowEnvFast = lowEnvSlow = lowPeakHold = 0.0f;
        kickCooldown = 0.0f;
        fluxMean = 0.0f; fluxVar = 0.0f;
        prevMag.fill (0.0f); rawMag.fill (0.0f);
        agcPeak = 1e-3f; agcLow = 1e-3f;
        lastLowFlux = 0.0f;
        for (auto& h : hist) h.fill (0.0f);
        histPos = 0;
        drumDet.reset();
        drumHop = 0;
        chromaX = chromaY = chromaW = 0.0f;
        feats = {};
    }

    void FeatureExtractor::push (const float* left, const float* right, int n)
    {
        const float fastA = std::exp (-1.0f / (0.002f * (float) sampleRate));
        const float fastR = std::exp (-1.0f / (0.045f * (float) sampleRate));
        for (int i = 0; i < n; ++i)
        {
            const float l = left != nullptr ? left[i] : 0.0f;
            const float r = right != nullptr ? right[i] : l;
            float m = 0.5f * (l + r);
            if (! std::isfinite (m)) m = 0.0f;
            ring[(size_t) ringPos] = m;
            ringPos = (ringPos + 1) & (fftSize - 1);
            waveRing[(size_t) waveRingPos] = m;
            waveRingPos = (waveRingPos + 1) & 1023;

            const float low = lowB.processSample (lowA.processSample (m));
            const float e = low * low;
            lowEnvFast = e > lowEnvFast ? fastA * lowEnvFast + (1.0f - fastA) * e : fastR * lowEnvFast + (1.0f - fastR) * e;
            lowPeakHold = std::max (lowPeakHold, lowEnvFast);

            ++totalSamples;
            if (++hopFill >= hop)
            {
                hopFill = 0;
                analyseHop();
            }
        }
    }

    void FeatureExtractor::analyseHop()
    {
        const float hopSec = (float) hop / (float) sampleRate;
        auto decayFor = [hopSec] (float seconds) { return std::exp (-hopSec / seconds); };
        auto smooth = [hopSec] (float& v, float target, float attack, float release)
        {
            const float tau = target > v ? attack : release;
            v += (target - v) * (1.0f - std::exp (-hopSec / std::max (1e-4f, tau)));
        };
        constexpr int NB = AudioFeatures::numBins;

        // --- FFT
        for (int i = 0; i < fftSize; ++i)
            fftData[(size_t) i] = ring[(size_t) ((ringPos + i) & (fftSize - 1))] * window[(size_t) i];
        std::fill (fftData.begin() + fftSize, fftData.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (fftData.data(), true);

        double sumSq = 0.0;
        for (int i = 0; i < hop; ++i)
        {
            const float v = ring[(size_t) ((ringPos - hop + i) & (fftSize - 1))];
            sumSq += (double) v * v;
        }
        const float rms = (float) std::sqrt (sumSq / hop);

        // AGC: Spitzenwert mit langsamem Abfall (~6 s)
        agcPeak = std::max (rms, agcPeak * decayFor (6.0f));
        agcPeak = std::max (agcPeak, 1e-4f);
        const float norm = 1.0f / agcPeak;

        // --- Log-Bänder (linear), Verlauf für den Zeit-Median
        const float magScale = 4.0f / (float) fftSize;
        std::array<float, NB> mag {};
        for (int b = 0; b < NB; ++b)
        {
            const int a0 = binEdges[(size_t) b], a1 = std::max (a0 + 1, binEdges[(size_t) b + 1]);
            float p = 0.0f;
            for (int k = a0; k < a1; ++k)
                p = std::max (p, fftData[(size_t) k]);
            const float tilt = 1.0f + 2.5f * (float) b / NB;   // Höhen leicht anheben (Musik fällt nach oben ab)
            mag[(size_t) b] = p * magScale * norm * tilt;
        }
        hist[(size_t) histPos] = mag;
        histPos = (histPos + 1) % histLen;

        // --- HPSS: harmonisch = Median über die Zeit (gehaltene Töne), perkussiv = Median über die Frequenz (Flächen)
        std::array<float, NB> maskH {};
        float percSum = 0.0f;
        {
            std::array<float, histLen> tv {};
            std::array<float, 9> fv {};
            for (int b = 0; b < NB; ++b)
            {
                for (int i = 0; i < histLen; ++i) tv[(size_t) i] = hist[(size_t) i][(size_t) b];
                std::nth_element (tv.begin(), tv.begin() + histLen / 2, tv.end());
                const float H = tv[(size_t) histLen / 2];
                int n = 0;
                for (int j = b - 4; j <= b + 4; ++j)
                    fv[(size_t) n++] = mag[(size_t) juce::jlimit (0, NB - 1, j)];
                std::nth_element (fv.begin(), fv.begin() + 4, fv.end());
                const float P = fv[4];
                const float h2 = H * H, p2 = P * P;
                maskH[(size_t) b] = h2 / (h2 + p2 + 1e-12f);
                percSum += mag[(size_t) b] * (1.0f - maskH[(size_t) b]);
            }
        }

        auto toUnit = [] (float m) { return juce::jlimit (0.0f, 1.0f, (20.0f * std::log10 (m + 1e-6f) + 54.0f) / 54.0f); };
        for (int b = 0; b < NB; ++b)
        {
            const float v = toUnit (mag[(size_t) b] * maskH[(size_t) b]);
            auto& s = feats.spectrum[(size_t) b];
            s = v > s ? s + (v - s) * 0.7f : s + (v - s) * (1.0f - decayFor (0.12f));
        }

        for (int i = 0; i < AudioFeatures::numBands; ++i)
        {
            float acc = 0.0f;
            for (int b = i * 16; b < i * 16 + 16; ++b)
                acc += feats.spectrum[(size_t) b];
            acc /= 16.0f;
            feats.bands[(size_t) i] = juce::jlimit (0.0f, 1.0f, (acc - 0.15f) / 0.75f);
        }
        feats.bass = 0.5f * (feats.bands[0] + feats.bands[1]);
        feats.mid = (feats.bands[2] + feats.bands[3] + feats.bands[4]) / 3.0f;
        feats.high = (feats.bands[5] + feats.bands[6] + feats.bands[7]) / 3.0f;
        smooth (feats.tonal, juce::jlimit (0.0f, 1.0f, 0.65f * feats.mid + 0.5f * feats.high), 0.05f, 0.35f);
        smooth (feats.drums, juce::jlimit (0.0f, 1.0f, percSum / (float) NB * 1.5f), 0.02f, 0.4f);

        // --- Tonhöhe: Spitzen im harmonischen Anteil 120 Hz..5 kHz → Tonklassen, Schwerpunkt
        {
            const double binHz = sampleRate / fftSize;
            const int k0 = std::max (2, (int) (120.0 / binHz)), k1 = std::min (fftSize / 2 - 2, (int) (5000.0 / binHz));
            float peakMax = 0.0f;
            for (int k = k0; k <= k1; ++k) peakMax = std::max (peakMax, fftData[(size_t) k]);
            std::array<float, 12> ch {};
            float wSum = 0.0f, hSum = 0.0f;
            for (int k = k0; k <= k1; ++k)
            {
                const float m = fftData[(size_t) k];
                if (m < 0.08f * peakMax || m <= fftData[(size_t) k - 1] || m < fftData[(size_t) k + 1]) continue;
                const int lb = fftToBin[(size_t) k];
                const float hm = lb >= 0 ? maskH[(size_t) lb] : 0.0f;
                if (hm < 0.3f) continue;
                const float a = fftData[(size_t) k - 1], c = fftData[(size_t) k + 1];
                const float den = a - 2.0f * m + c;
                const float d = std::abs (den) > 1e-12f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / den) : 0.0f;
                const double hz = (k + d) * binHz;
                const double midi = 69.0 + 12.0 * std::log2 (hz / 440.0);
                const int pc = ((int) std::lround (midi) % 12 + 12) % 12;
                const float w = m * m * hm;
                ch[(size_t) pc] += w;
                wSum += w;
                hSum += w * (float) (std::log2 (hz / 120.0) / std::log2 (5000.0 / 120.0));
            }
            const float present = juce::jlimit (0.0f, 1.0f, feats.tonal * 2.5f);
            float vx = 0.0f, vy = 0.0f;
            if (wSum > 0.0f)
            {
                for (int i = 0; i < 12; ++i)
                {
                    const float c = ch[(size_t) i] / wSum;
                    smooth (feats.chroma[(size_t) i], c, 0.15f, 0.4f);
                    const double ang = juce::MathConstants<double>::twoPi * (double) ((i * 7) % 12) / 12.0;   // Quintenzirkel
                    vx += c * (float) std::cos (ang);
                    vy += c * (float) std::sin (ang);
                }
                smooth (feats.pitchHeight, juce::jlimit (0.0f, 1.0f, hSum / wSum), 0.2f, 0.4f);
            }
            smooth (chromaX, vx * present, 0.3f, 0.6f);
            smooth (chromaY, vy * present, 0.3f, 0.6f);
            feats.pitchX = chromaX;
            feats.pitchY = chromaY;
            feats.pitchAmt = juce::jlimit (0.0f, 1.0f, std::sqrt (chromaX * chromaX + chromaY * chromaY) * 1.6f);
            if (chromaX != 0.0f || chromaY != 0.0f)
            {
                float hue = (float) (std::atan2 (chromaY, chromaX) / juce::MathConstants<double>::twoPi);
                feats.pitchHue = hue < 0.0f ? hue + 1.0f : hue;
            }
        }

        // --- Schlagzeug-Treffer (alle 2 Hops, ~21 ms) und Ton-Einsätze
        feats.kick *= decayFor (0.18f);
        feats.kickEnv *= decayFor (0.22f);
        feats.snare *= decayFor (0.14f);
        feats.hat *= decayFor (0.1f);
        feats.onset *= decayFor (0.08f);
        feats.note *= decayFor (0.3f);
        if (++drumHop >= 2)
        {
            drumHop = 0;
            const int N = DrumDetector::fftSize;   // = fftSize
            for (int i = 0; i < N; ++i)
                drumWindow[(size_t) i] = ring[(size_t) ((ringPos + i) & (fftSize - 1))];
            if (offL != nullptr)
            {
                const int nf = (int) std::lround (DrumDetector::futureSeconds * sampleRate);
                futureBuf.assign ((size_t) nf, 0.0f);
                for (int i = 0; i < nf; ++i)
                {
                    const int64_t s = totalSamples + i;
                    if (s < offN) futureBuf[(size_t) i] = 0.5f * (offL[s] + offR[s]);
                }
                drumDet.setFuture (futureBuf.data(), nf);
            }
            const float gain = juce::jlimit (1.0f, 4.0f, 0.12f / agcPeak);   // leise Mischungen anheben
            const auto h = drumDet.update (drumWindow.data(), 2.0f * hopSec, 2 * hop, gain);
            if (h.kick || h.snare)
            {
                feats.kick = 1.0f;
                ++feats.kickCount;
                feats.onset = 1.0f;
            }
            if (h.kick)  { ++feats.drumKickCount; feats.kickEnv = 1.0f; }
            if (h.snare) feats.kickEnv = std::max (feats.kickEnv, 0.75f);
            if (h.snare || h.snareBody) feats.snare = 1.0f;
            if (h.hat)   { feats.hat = 1.0f; feats.onset = std::max (feats.onset, 0.6f); }
            if (h.tone && feats.tonal > 0.08f) { feats.note = 1.0f; ++feats.noteCount; }
        }

        // --- Lautheit (ganze Mischung)
        const float loudDb = 20.0f * std::log10 (rms + 1e-6f) - 20.0f * std::log10 (agcPeak);
        const float loud = juce::jlimit (0.0f, 1.0f, (loudDb + 30.0f) / 30.0f) * juce::jlimit (0.0f, 1.0f, (20.0f * std::log10 (rms + 1e-6f) + 70.0f) / 20.0f);
        feats.loudness = feats.loudness + (loud - feats.loudness) * (1.0f - decayFor (0.15f));

        // --- Wellenform: letzte 1024 Samples auf 128 Punkte
        for (int i = 0; i < AudioFeatures::waveLength; ++i)
        {
            float acc = 0.0f;
            for (int k = 0; k < 8; ++k)
                acc += waveRing[(size_t) ((waveRingPos + i * 8 + k) & 1023)];
            feats.wave[(size_t) i] = juce::jlimit (-1.0f, 1.0f, acc / 8.0f * norm * 0.5f);
        }
    }

    //==================================================================================================================
    void BeatClock::setHostPosition (double ppq, double hb, double atTime, bool playing)
    {
        hostPpq = ppq; hostBpm = hb > 0 ? hb : hostBpm; hostTime = atTime; hostPlaying = playing;
    }

    void BeatClock::tap (double t)
    {
        if (! taps.empty() && (t - taps.back() > 2.0 || t < taps.back()))
            taps.clear();
        taps.push_back (t);
        if (taps.size() > 8)
            taps.erase (taps.begin());
        if (taps.size() >= 2)
        {
            const double avg = (taps.back() - taps.front()) / (double) (taps.size() - 1);
            if (avg > 0.25 && avg < 1.5)
                bpm = juce::jlimit (40.0, 240.0, 60.0 / avg);
        }
        anchorTime = t;
        anchorBeat = std::floor (beatsAt (t - 1e-6) + 0.5);
        source = Source::tap;
    }

    double BeatClock::beatsAt (double t) const
    {
        if (source == Source::host)
        {
            const double dt = hostPlaying ? t - hostTime : 0.0;
            return hostPpq + dt * hostBpm / 60.0;
        }
        return anchorBeat + (t - anchorTime) * bpm / 60.0;
    }

    void BeatClock::fill (AudioFeatures& f, double t) const
    {
        const double beats = beatsAt (t);
        f.beatPosition = beats;
        f.beatPhase = (float) (beats - std::floor (beats));
        const double bars = beats / 4.0;
        f.barPhase = (float) (bars - std::floor (bars));
        f.bpm = (float) (source == Source::host ? hostBpm : bpm);
    }
}
