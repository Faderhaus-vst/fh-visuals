#pragma once

// FH Visuals: Audio vom Audio-Thread zum Render-Thread (ein Schreiber, ein Leser, ohne Sperren) + Takt des Hosts.

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

namespace fhvis
{
    class AudioTap
    {
    public:
        AudioTap()   { buffer.setSize (2, capacity); }

        /** Audio-Thread. Zu viel (Leser hängt): Rest wird verworfen. */
        void push (const float* l, const float* r, int n)
        {
            int s1, n1, s2, n2;
            fifo.prepareToWrite (n, s1, n1, s2, n2);
            if (n1 > 0) { buffer.copyFrom (0, s1, l, n1); buffer.copyFrom (1, s1, r != nullptr ? r : l, n1); }
            if (n2 > 0) { buffer.copyFrom (0, s2, l + n1, n2); buffer.copyFrom (1, s2, (r != nullptr ? r : l) + n1, n2); }
            fifo.finishedWrite (n1 + n2);
        }

        /** Render-Thread: alles Verfügbare an fn (links, rechts, n) geben. */
        template <typename Fn>
        int drain (Fn&& fn)
        {
            int s1, n1, s2, n2;
            const int ready = fifo.getNumReady();
            fifo.prepareToRead (ready, s1, n1, s2, n2);
            if (n1 > 0) fn (buffer.getReadPointer (0, s1), buffer.getReadPointer (1, s1), n1);
            if (n2 > 0) fn (buffer.getReadPointer (0, s2), buffer.getReadPointer (1, s2), n2);
            fifo.finishedRead (n1 + n2);
            return n1 + n2;
        }

        void clear()   { fifo.reset(); }

        std::atomic<double> sampleRate { 48000.0 };
        // Takt aus dem Host (Audio-Thread schreibt)
        std::atomic<double> hostPpq { 0.0 }, hostBpm { 120.0 }, hostStampSec { 0.0 };
        std::atomic<bool> hostPlaying { false }, hostHasTempo { false };
        std::atomic<int64_t> samplesPushed { 0 };

    private:
        static constexpr int capacity = 1 << 17;
        juce::AbstractFifo fifo { capacity };
        juce::AudioBuffer<float> buffer;
    };
}
