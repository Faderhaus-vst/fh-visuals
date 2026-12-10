#pragma once

// FH Visuals Engine: nahtloser Loop-Export (für Social-Media-/VJ-Clips).
//
// Ausgabe = N Bilder, deren letztes nahtlos ins erste übergeht – auch für Simulationen (Rauch, Teilchen,
// Rückkopplung), die sich nicht periodisch machen lassen. Verfahren:
//   Zeitachse A läuft von Bild 0 bis N+F-1, Ausgabe j = A[F + j] für j < N-F;
//   die letzten F Ausgabebilder blenden A[N + k] in B[k] über (B = zweite, identisch gestartete Engine,
//   k = 0..F-1, Gewicht (k+1)/F). Danach folgt wieder Ausgabe 0 = A[F] = B[F] → kein Sprung.
// Beide Engines sind deterministisch und bekommen dieselben Merkmale für dieselbe Bildnummer.
//
// Ton: dieselbe Abbildung (Ausgabebild j ↔ Zeitachse) – mapFrame() liefert sie für den Aufrufer.

#include "Engine.h"
#include <functional>

namespace fhvis
{
    struct LoopExport
    {
        struct Settings
        {
            int width = 1920, height = 1080;
            double fps = 60.0;
            int frames = 960;          // N: Länge des Loops in Bildern
            int fadeFrames = 60;       // F: Überblendung (< N)
            uint32_t seed = 1;
            Engine::Options options;
        };

        struct Mapping { int a = 0, b = -1; float weightB = 0.0f; };   // Ausgabe = mix (A[a], B[b], weightB)

        static Mapping mapFrame (int outIndex, int frames, int fadeFrames);

        /** setup: Szene/Regler/Medien einstellen (für beide Engines gleich).
            features: Merkmale für Zeitachsen-Bild n (deterministisch, inkl. Beat-Position).
            sink: fertiges Ausgabebild (BGRA, Zeilen von oben) mit Index j. GL-Kontext muss aktuell sein. */
        static bool render (const Settings&, const std::function<void (Engine&)>& setup,
                            const std::function<AudioFeatures (int)>& features,
                            const std::function<void (const std::vector<uint8_t>&, int)>& sink,
                            juce::String& error);
    };
}
