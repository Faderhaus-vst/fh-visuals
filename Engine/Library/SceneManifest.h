#pragma once

// FH Visuals: Beschreibung einer Szene (scene.json) - eingebaut oder als Paket (.fhscene).
//
// Ein Paket enthält NUR Daten: scene.json, GLSL-Shader, Vorschaubilder, Presets. Ausgeführt wird es von einer
// eingebauten, geprüften Laufzeit ("runtime"): raymarch, particles, image, model, coral, sand, fractal, fluid.
// Neue Laufzeiten kommen nur mit einem Plugin-Update - Pakete können keinen nativen Code mitbringen.
//
// scene.json (format 1):
// {
//   "format": 1, "id": "gyre", "version": "1.0.0", "minEngine": "0.2.0",
//   "name": {"en": "Gyre", "de": "Gyre"}, "description": {"en": "...", "de": "..."},
//   "style": "abstract", "tags": ["rings", "depth"], "energy": 4,
//   "reacts": ["drums", "bass", "melody"], "supports": ["loop", "text"],
//   "runtime": "raymarch",
//   "raymarch": { "shader": "gyre", "worldPeriod": 1, "speed": [0, 0], "phaseSpeeds": [a, b, c, d],
//                 "scale": [low, medium, high, ultra], "steps": [80, 120, 170, 260] },
//   "shaders": ["gyre"],                         // Dateien shaders/<name>.glsl
//   "params": [                                  // Einstellungen der Szene (Schema)
//     { "id": "speed", "type": "float", "slot": 0, "default": 0.4, "name": {"en": "Speed", "de": "Tempo"} },
//     { "id": "core", "type": "choice", "uniform": "uCoreKind", "default": 0,
//       "options": [{"en": "Sun", "de": "Sonne"}, {"en": "Void", "de": "Leere"}], "name": {...} },
//     { "id": "rim", "type": "colour", "uniform": "uRimCol", "default": "#36e0c8", "name": {...} },
//     { "id": "mirror", "type": "bool", "uniform": "uMirror", "default": false, "name": {...} }
//   ]
// }
// "slot" 0..7 = Regler uP[slot], automatisierbar (Host-Makros m1..m8). Ohne slot: eigene Uniform (float; colour = vec3),
// im Projekt gespeichert, nicht automatisierbar.

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>
#include <vector>

namespace fhvis
{
    /** Version der Engine (Pakete verlangen mindestens "minEngine"). */
    inline constexpr const char* engineVersion = "0.2.0";

    /** "1.2.10" < "1.10.0" (numerisch je Stelle). */
    int compareVersions (const juce::String& a, const juce::String& b);

    struct Localised
    {
        juce::String en, de;
        juce::String get (bool german) const   { return german && de.isNotEmpty() ? de : en; }
    };

    struct ParamSpec
    {
        enum class Type { floatValue, intValue, boolValue, choice, colour };
        juce::String id;
        Type type = Type::floatValue;
        Localised name;
        float defaultValue = 0.5f, minValue = 0.0f, maxValue = 1.0f;
        juce::Colour defaultColour { 0xffffffff };
        std::vector<Localised> options;
        int slot = -1;               // 0..7: uP[slot] (automatisierbar)
        juce::String uniform;        // sonst: eigene Uniform
        juce::String group;          // optional: Abschnitt im Einstellungsbereich
    };

    struct SceneManifest
    {
        int format = 1;
        juce::String id, version { "1.0.0" }, minEngine { "0.1.0" }, runtime;
        Localised name, description;
        juce::String style;
        juce::StringArray tags, reacts, supports;
        int energy = 3;
        std::vector<ParamSpec> params;
        juce::StringArray shaders;

        // runtime "raymarch"
        juce::String rmShader;
        double worldPeriod = 1.0;
        float minSpeed = 0.0f, maxSpeed = 0.0f;
        float phaseSpeeds[4] { 0.05f, 0.13f, 0.31f, 1.0f };
        float scale[4] { 0.5f, 0.7f, 1.0f, 1.5f };
        int steps[4] { 80, 120, 170, 260 };

        // woher
        bool builtIn = false;
        juce::File directory;        // installiertes Paket (leer bei eingebauten)

        bool supportsFeature (const juce::String& s) const   { return supports.contains (s); }
        const ParamSpec* slotParam (int slot) const;

        /** Aus JSON lesen und prüfen (id-Zeichen, Laufzeit bekannt, Werte im Bereich). */
        bool parse (const juce::var& json, juce::String& error);
        bool parse (const juce::String& jsonText, juce::String& error);
        static bool isKnownRuntime (const juce::String&);
        static bool isValidId (const juce::String&);
    };
}
