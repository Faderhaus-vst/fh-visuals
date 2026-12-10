#include "LoopExport.h"

namespace fhvis
{
    LoopExport::Mapping LoopExport::mapFrame (int j, int n, int f)
    {
        Mapping m;
        f = juce::jlimit (0, juce::jmax (0, n - 1), f);
        if (j < n - f)
        {
            m.a = f + j;
            return m;
        }
        const int k = j - (n - f);
        m.a = n + k;
        m.b = k;
        m.weightB = (float) (k + 1) / (float) juce::jmax (1, f);
        return m;
    }

    bool LoopExport::render (const Settings& s, const std::function<void (Engine&)>& setup,
                             const std::function<AudioFeatures (int)>& features,
                             const std::function<void (const std::vector<uint8_t>&, int)>& sink,
                             juce::String& error)
    {
        const int n = s.frames, f = juce::jlimit (0, juce::jmax (0, n - 1), s.fadeFrames);
        if (n <= 1) { error = "Loop too short"; return false; }

        Engine a, b;
        if (! a.init (s.options, error)) return false;
        if (f > 0 && ! b.init (s.options, error)) return false;
        a.reset (s.seed);
        setup (a);
        if (f > 0) { b.reset (s.seed); setup (b); }

        std::vector<uint8_t> pa, pb, out;
        for (int t = 0; t < n + f; ++t)
        {
            const double time = (double) t / s.fps;
            a.setFeatures (features (t));
            a.render (time, s.width, s.height);
            if (t < f)
                continue;   // Vorlauf von A (wird am Ende über B nachgeholt)
            if (! a.readPixels (pa)) { error = "readPixels failed"; return false; }
            if (t < n)
            {
                sink (pa, t - f);
                continue;
            }
            const int k = t - n;
            b.setFeatures (features (k));
            b.render ((double) k / s.fps, s.width, s.height);
            if (! b.readPixels (pb)) { error = "readPixels failed"; return false; }
            const float w = (float) (k + 1) / (float) f;
            const int wi = juce::roundToInt (w * 256.0f);
            out.resize (pa.size());
            for (size_t i = 0; i < pa.size(); ++i)
                out[i] = (uint8_t) ((pa[i] * (256 - wi) + pb[i] * wi + 128) >> 8);
            sink (out, n - f + k);
        }
        a.shutdown();
        b.shutdown();
        return true;
    }
}
