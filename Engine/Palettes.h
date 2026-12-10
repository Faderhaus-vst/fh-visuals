#pragma once

// FH Visuals Engine: Farbpaletten (5 Stützstellen, linear RGB, Werte > 1 erlaubt = HDR-Leuchten).

#include <array>

namespace fhvis
{
    struct Palette
    {
        const char* id;
        const char* name;
        const char* nameDe;
        std::array<std::array<float, 3>, 5> stops;   // sRGB 0..1 (wird beim Hochladen linearisiert)
        float glow;                                   // Faktor für die hellste Stelle (HDR)
    };

    int numPalettes();
    const Palette& palette (int index);
    /** 256 Werte RGB (linear, float), Mischung a→b mit t. */
    void bakePalette (int a, int b, float t, float hueShift, float* rgb256x3);
}
