#include "Palettes.h"
#include <cmath>
#include <algorithm>

namespace fhvis
{
    namespace
    {
        // Eigene Paletten: dunkel → Mitte → hell, damit Szenen Tiefe und Lichter aus einer Kurve bekommen.
        const Palette palettes[] = {
            { "ember",    "Ember",       "Glut",        {{ {0.02f, 0.01f, 0.02f}, {0.35f, 0.04f, 0.06f}, {0.86f, 0.24f, 0.05f}, {1.00f, 0.62f, 0.20f}, {1.00f, 0.93f, 0.78f} }}, 2.2f },
            { "glacier",  "Glacier",     "Gletscher",   {{ {0.01f, 0.02f, 0.05f}, {0.03f, 0.16f, 0.32f}, {0.10f, 0.50f, 0.74f}, {0.55f, 0.86f, 0.95f}, {0.95f, 1.00f, 1.00f} }}, 2.0f },
            { "neon",     "Neon Bloom",  "Neonblüte",   {{ {0.03f, 0.00f, 0.06f}, {0.36f, 0.02f, 0.55f}, {0.95f, 0.10f, 0.60f}, {0.20f, 0.85f, 1.00f}, {0.90f, 1.00f, 0.95f} }}, 2.4f },
            { "acid",     "Acid Lime",   "Säure",       {{ {0.00f, 0.03f, 0.02f}, {0.02f, 0.25f, 0.18f}, {0.35f, 0.80f, 0.10f}, {0.92f, 1.00f, 0.15f}, {1.00f, 1.00f, 0.85f} }}, 2.0f },
            { "gold",     "Gold Leaf",   "Blattgold",   {{ {0.03f, 0.02f, 0.01f}, {0.25f, 0.13f, 0.04f}, {0.70f, 0.45f, 0.12f}, {1.00f, 0.80f, 0.40f}, {1.00f, 0.97f, 0.85f} }}, 2.2f },
            { "violet",   "Ultraviolet", "Ultraviolett",{{ {0.01f, 0.00f, 0.04f}, {0.12f, 0.03f, 0.35f}, {0.45f, 0.15f, 0.95f}, {0.85f, 0.45f, 1.00f}, {1.00f, 0.88f, 1.00f} }}, 2.3f },
            { "coral",    "Coral Dusk",  "Korallen",    {{ {0.03f, 0.02f, 0.06f}, {0.25f, 0.08f, 0.30f}, {0.90f, 0.30f, 0.35f}, {1.00f, 0.65f, 0.40f}, {1.00f, 0.92f, 0.75f} }}, 2.1f },
            { "mono",     "Mono",        "Mono",        {{ {0.00f, 0.00f, 0.00f}, {0.10f, 0.10f, 0.11f}, {0.40f, 0.40f, 0.42f}, {0.80f, 0.80f, 0.82f}, {1.00f, 1.00f, 1.00f} }}, 2.0f },
            { "teal",     "Deep Sea",    "Tiefsee",     {{ {0.00f, 0.02f, 0.03f}, {0.00f, 0.18f, 0.22f}, {0.05f, 0.62f, 0.58f}, {0.55f, 1.00f, 0.80f}, {0.95f, 1.00f, 0.95f} }}, 2.1f },
            { "rgb",      "Spectrum",    "Spektrum",    {{ {0.90f, 0.10f, 0.20f}, {1.00f, 0.75f, 0.10f}, {0.20f, 0.90f, 0.40f}, {0.10f, 0.50f, 1.00f}, {0.80f, 0.20f, 0.95f} }}, 1.6f },
        };

        float toLinear (float c)   { return c <= 0.04045f ? c / 12.92f : std::pow ((c + 0.055f) / 1.055f, 2.4f); }

        void sample (const Palette& p, float t, float* out)
        {
            const float x = std::clamp (t, 0.0f, 1.0f) * 4.0f;
            const int i = std::min (3, (int) x);
            const float f = x - (float) i;
            const float s = f * f * (3.0f - 2.0f * f);
            for (int c = 0; c < 3; ++c)
            {
                const float v = p.stops[(size_t) i][(size_t) c] + (p.stops[(size_t) i + 1][(size_t) c] - p.stops[(size_t) i][(size_t) c]) * s;
                out[c] = toLinear (v);
            }
            // oberes Ende leuchtet (HDR)
            const float g = 1.0f + (p.glow - 1.0f) * std::pow (std::clamp (t, 0.0f, 1.0f), 3.0f);
            for (int c = 0; c < 3; ++c)
                out[c] *= g;
        }

        void hueRotate (float* rgb, float turns)
        {
            if (std::abs (turns) < 1e-4f)
                return;
            const float a = turns * 6.2831853f, c = std::cos (a), s = std::sin (a);
            const float k = 1.0f / 3.0f, sq = std::sqrt (k);
            const float m[9] = {
                c + (1 - c) * k,        k * (1 - c) - sq * s,   k * (1 - c) + sq * s,
                k * (1 - c) + sq * s,   c + k * (1 - c),        k * (1 - c) - sq * s,
                k * (1 - c) - sq * s,   k * (1 - c) + sq * s,   c + k * (1 - c) };
            const float r = rgb[0], g = rgb[1], b = rgb[2];
            rgb[0] = std::max (0.0f, m[0] * r + m[1] * g + m[2] * b);
            rgb[1] = std::max (0.0f, m[3] * r + m[4] * g + m[5] * b);
            rgb[2] = std::max (0.0f, m[6] * r + m[7] * g + m[8] * b);
        }
    }

    int numPalettes()   { return (int) (sizeof (palettes) / sizeof (palettes[0])); }
    const Palette& palette (int i)   { return palettes[std::clamp (i, 0, numPalettes() - 1)]; }

    void bakePalette (int a, int b, float t, float hueShift, float* out)
    {
        const auto& pa = palette (a);
        const auto& pb = palette (b);
        for (int i = 0; i < 256; ++i)
        {
            float ca[3], cb[3];
            const float x = (float) i / 255.0f;
            sample (pa, x, ca);
            sample (pb, x, cb);
            for (int c = 0; c < 3; ++c)
                out[i * 3 + c] = ca[c] + (cb[c] - ca[c]) * t;
            hueRotate (out + i * 3, hueShift);
        }
    }
}
