#include "DrumDetector.h"
#include <algorithm>
#include <cmath>

namespace fhvis
{
    namespace
    {
        inline float follow (float current, float target, float dt, float attack, float release)
        {
            const float tau = target > current ? attack : release;
            return current + (target - current) * (1.0f - std::exp (-dt / std::max (1.0e-4f, tau)));
        }
    }

    void DrumDetector::prepare (double sr)
    {
        sampleRate = sr > 0.0 ? sr : 48000.0;
        hann.resize ((size_t) fftSize);
        for (int i = 0; i < fftSize; ++i)
            hann[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (fftSize - 1));
        blockSize = std::max (16, (int) std::round (sampleRate * 0.004));
        lpCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 230.0f / (float) sampleRate);   // 4 Pole: -3 dB ~100 Hz
        hpCoeff = std::exp (-juce::MathConstants<float>::twoPi * 30.0f / (float) sampleRate);
        reset();
    }

    void DrumDetector::reset()
    {
        power.fill (0.0f); prev1.fill (0.0f); prev2.fill (0.0f); rise.fill (0.0f);
        avgMidPower = avgHighPower = avgAllPower = 0.0f;
        sinceKick = sinceSnare = sinceHat = sinceMidHit = sinceHighHit = sinceTonal = 1.0f;
        lowFilter = {};
        blockFill = 0; blockSum = 0.0f;
        blocks.fill (0.0f);
        pendingPeak = pendingBefore = 0.0f; pendingAge = -1.0f; bassPenalty = 0.0f;
        sinceWeakLow = 1.0f; weakPeak = weakBefore = 0.0f;
        heldKick = 0;
        bodyAge = -1; bodyPower = bodyFloor = lastBodyTotal = 0.0f;
        future.clear();
    }

    DrumDetector::BandRise DrumDetector::bandRise (double fromHz, double toHz, float averagePower)
    {
        const int a = juce::jlimit (2, specBins - 2, (int) (fromHz * fftSize / sampleRate));
        const int b = juce::jlimit (a + 1, specBins - 1, (int) (toHz * fftSize / sampleRate));
        const auto n = (size_t) (b - a);
        BandRise r;
        for (int k = a; k < b; ++k)
        {
            r.sum += rise[(size_t) k];
            r.total += power[(size_t) k];
        }
        const auto median = [this, n] (const float* values)
        {
            scratch.assign (values, values + n);
            std::nth_element (scratch.begin(), scratch.begin() + (std::ptrdiff_t) (n / 2), scratch.end());
            return scratch[n / 2];
        };
        const float mean = r.sum / (float) n;
        if (mean > 0.0f)
            r.flatness = median (rise.data() + a) / mean;   // Fläche (Schlag) ~0,5..0,7, Kamm (Ton) ~0
        r.overFloor = mean / (median (prev1.data() + a) + 0.002f * averagePower / (float) n + 1.0e-12f);
        return r;
    }

    bool DrumDetector::pushLowBlock (float rms, float& peak, float& beforeOut)
    {
        for (int i = 0; i < numBlocks - 1; ++i)
            blocks[(size_t) i] = blocks[(size_t) i + 1];
        blocks[(size_t) numBlocks - 1] = rms * rms;

        // 24-ms-Mittel der Leistung (eine Periode tiefer Töne), Bezug: lautestes Mittel der ~110 ms davor
        const int span = 6;
        const auto meanPower = [this, span] (int end)
        {
            float p = 0.0f;
            for (int i = end - span + 1; i <= end; ++i)
                p += blocks[(size_t) i];
            return p / (float) span;
        };
        float beforePower = 0.0f;
        for (int end = numBlocks - 1 - span; end >= numBlocks - 1 - span - 22; --end)
            beforePower = std::max (beforePower, meanPower (end));
        const float curPower = std::min (meanPower (numBlocks - 1), meanPower (numBlocks - 2));
        const float cur = std::sqrt (curPower), before = std::sqrt (beforePower);
        const float gate = 0.012f;   // ~ -38 dBFS im Tiefton
        if (cur <= gate || cur <= 1.15f * before + 0.004f)
            return false;
        if (cur > peak)
        {
            peak = cur;
            beforeOut = before;
        }
        return true;
    }

    DrumDetector::Hits DrumDetector::update (const float* window, float dt, int newSamples, float gain)
    {
        dt = juce::jlimit (1.0e-3f, 0.25f, dt);
        newSamples = juce::jlimit (0, fftSize, newSamples);

        for (int i = 0; i < fftSize; ++i)
            work[(size_t) i] = window[i] * gain * hann[(size_t) i];
        std::fill (work.begin() + fftSize, work.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (work.data(), true);
        const float norm = 4.0f / (float) fftSize;

        sinceKick += dt; sinceSnare += dt; sinceHat += dt; sinceMidHit += dt; sinceHighHit += dt;

        // Zuwachs je Bin über dem Maximum der letzten zwei Analysen und der Nachbarn: nur was sich mehr als verdoppelt
        for (int k = 0; k < specBins; ++k)
        {
            const float m = work[(size_t) k] * norm;
            power[(size_t) k] = m * m;
        }
        rise[0] = rise[(size_t) specBins - 1] = 0.0f;
        for (int k = 1; k < specBins - 1; ++k)
        {
            const auto i = (size_t) k;
            const float ref = std::max (std::max ({ prev1[i - 1], prev1[i], prev1[i + 1] }), std::max ({ prev2[i - 1], prev2[i], prev2[i + 1] }));
            rise[i] = std::max (0.0f, power[i] - 2.0f * ref);
        }
        const auto midBand = bandRise (200.0, 2500.0, avgMidPower), highBand = bandRise (3500.0, 14000.0, avgHighPower);
        const auto bodyBand = bandRise (600.0, 3000.0, avgMidPower);   // Snare-Körper über dem Grundton eines Kicks
        prev2 = prev1;
        prev1 = power;

        float allPower = 0.0f;
        for (int k = 2; k < specBins; ++k)
            allPower += power[(size_t) k];
        const float midGate = std::max (5.0e-5f, 6.0e-4f * avgAllPower), highGate = std::max (2.0e-5f, 6.0e-4f * avgAllPower);
        avgAllPower = follow (avgAllPower, allPower, dt, 0.3f, 0.3f);
        const bool midPerc = midBand.sum > midGate && midBand.flatness > 0.25f && midBand.overFloor > 3.0f;
        const bool highPerc = highBand.sum > highGate && highBand.flatness > 0.25f && highBand.overFloor > 3.0f;
        const bool highSome = highBand.sum > highGate && highBand.flatness > 0.15f && highBand.overFloor > 1.5f;
        const float avgMidPowerBefore = avgMidPower;
        avgMidPower = follow (avgMidPower, midBand.total, dt, 0.3f, 0.3f);
        avgHighPower = follow (avgHighPower, highBand.total, dt, 0.3f, 0.3f);

        Hits hits;
        // ein Ton setzt ein: deutlicher Zuwachs in den Mitten, aber nur auf den Obertönen (Kamm)
        sinceTonal += dt;
        if (midBand.sum > 0.6f * avgMidPowerBefore + midGate && midBand.flatness < 0.08f)
        {
            sinceTonal = 0.0f;
            hits.tone = true;
        }
        if (midPerc) sinceMidHit = 0.0f;
        if (highPerc || highSome) sinceHighHit = 0.0f;
        const bool click = sinceMidHit < 0.05f || sinceHighHit < 0.05f;

        // Kick: Tiefton-Hüllkurve der neuen Samples in 4-ms-Blöcken
        bool lowCandidate = false;
        float lowPeak = 0.0f, lowBefore = 0.0f;
        sinceWeakLow += dt;
        for (int i = fftSize - newSamples; i < fftSize; ++i)
        {
            const float y = lowFilter.process (window[i] * gain, lpCoeff, hpCoeff);
            blockSum += y * y;
            if (++blockFill >= blockSize)
            {
                if (pushLowBlock (std::sqrt (blockSum / (float) blockSize), lowPeak, lowBefore))
                    lowCandidate = true;
                blockSum = 0.0f;
                blockFill = 0;
            }
        }

        const bool needsDecay = lowCandidate && ! click;
        if (lowCandidate)
        {
            sinceWeakLow = 0.0f;
            weakPeak = lowPeak;
            weakBefore = lowBefore;
        }
        else if (click && sinceWeakLow < 0.06f && sinceKick > 0.14f)
        {
            lowCandidate = true;
            lowPeak = weakPeak;
            lowBefore = weakBefore;
        }
        if (click)
            pendingAge = -1.0f;

        // live: ein klickloser Einsatz, der nach 130 ms noch steht, war ein Basston → klicklose Einsätze 2,5 s sperren
        bassPenalty = std::max (0.0f, bassPenalty - dt);
        if (pendingAge >= 0.0f)
        {
            pendingAge += dt;
            if (pendingAge >= 0.13f)
            {
                float now = 0.0f;
                for (int i = numBlocks - 6; i < numBlocks; ++i)
                    now += blocks[(size_t) i];
                now = std::sqrt (now / 6.0f);
                if (now > pendingBefore + 0.6f * (pendingPeak - pendingBefore))
                    bassPenalty = 2.5f;
                pendingAge = -1.0f;
            }
        }

        bool kickNow = false;
        if (heldKick == 1 && sinceTonal > 0.07f && sinceKick > 0.14f && sinceSnare > 0.11f)
            kickNow = true;
        heldKick = 0;

        if (lowCandidate && sinceKick > 0.14f && sinceSnare > 0.11f && ! kickNow)
        {
            kickNow = true;
            if (needsDecay)
            {
                if (! future.empty())
                {
                    // offline: Kick, wenn der Tiefton in 60..160 ms wieder wenigstens zur Hälfte zurückfällt
                    auto filter = lowFilter;
                    float sum = 0.0f, early = lowPeak, late = 1.0e9f, middle = 0.0f;
                    int fill = 0;
                    std::vector<float> ahead;
                    for (auto x : future)
                    {
                        const float y = filter.process (x * gain, lpCoeff, hpCoeff);
                        sum += y * y;
                        if (++fill >= blockSize)
                        {
                            ahead.push_back (sum / (float) blockSize);
                            sum = 0.0f;
                            fill = 0;
                        }
                    }
                    const int span = 6;
                    for (int i = 0; i + span <= (int) ahead.size(); ++i)
                    {
                        float mean = 0.0f;
                        for (int j = 0; j < span; ++j)
                            mean += ahead[(size_t) (i + j)];
                        const float rms = std::sqrt (mean / (float) span);
                        const float t = (float) (i * blockSize) / (float) sampleRate;
                        if (t < 0.04f)       early = std::max (early, rms);
                        else if (t < 0.06f)  middle = std::max (middle, rms);
                        else                 late = std::min (late, rms);
                    }
                    // und ein deutlicher Sprung (Pumpen/Lautwerden von Flächen ist kein Kick, auch wenn es wieder fällt)
                    kickNow = late < lowBefore + 0.5f * (early - lowBefore) && lowPeak > 1.5f * lowBefore + 0.004f
                           && middle < lowBefore + 0.9f * (early - lowBefore);   // ein Kick klingt sofort ab, ein Basston hält erst
                }
                else if (bassPenalty > 0.0f || lowPeak < 2.0f * lowBefore + 0.004f)
                    kickNow = false;
                else
                {
                    pendingPeak = lowPeak;
                    pendingBefore = lowBefore;
                    pendingAge = 0.0f;
                }
                // ohne Anschlag erst im nächsten Schritt zeigen (bis dahin ist klar, ob ein Ton einsetzt)
                heldKick = kickNow ? 1 : 0;
                kickNow = false;
            }
        }
        future.clear();

        const bool snareNow = midPerc && sinceHighHit < 0.05f && sinceSnare > 0.12f && sinceKick > 0.12f && ! kickNow;
        hits.kick = kickNow;
        hits.snare = snareNow;
        // Snare/Clap-Körper: rauschiger Anschlag über dem Kick-Grundton, der nach ~40 ms noch klingt (ein Kick-Klick nicht)
        if (bodyAge >= 0 && ++bodyAge >= 2)
        {
            hits.snareBody = bodyBand.total - bodyFloor > 0.03f * (bodyPower - bodyFloor);   // über gehaltenen Tönen gemessen
            bodyAge = -1;
        }
        if (bodyBand.sum > 0.5f * midGate && bodyBand.flatness > 0.25f && bodyBand.overFloor > 3.0f && sinceHighHit < 0.05f)
        {
            bodyAge = 0;
            bodyPower = bodyBand.total;
            bodyFloor = lastBodyTotal;
        }
        lastBodyTotal = bodyBand.total;
        hits.hat = highPerc && sinceHat > 0.07f;
        if (kickNow)   sinceKick = 0.0f;
        if (snareNow)  sinceSnare = 0.0f;
        if (hits.hat)  sinceHat = 0.0f;
        return hits;
    }
}
