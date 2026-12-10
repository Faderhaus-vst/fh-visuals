#pragma once

// FH Visuals Engine: Grundklasse der Szenen.
//
// Eine Szene rendert in ein HDR-Ziel (RGBA16F, linear). Nachbearbeitung (Bloom, Tonemapping, Körnung) macht die
// Engine. Simulationen laufen mit ctx.dt weiter; gleiche Abfolge von Aufrufen → gleiches Bild.

#include "Gl.h"
#include "AudioFeatures.h"
#include <array>

namespace fhvis
{
    class Media;

    struct ParamInfo
    {
        const char* id = "";        // stabil (Automation, Presets)
        const char* name = "";      // Englisch
        const char* nameDe = "";    // Deutsch
        float defaultValue = 0.5f;
    };

    static constexpr int numSceneParams = 8;

    struct SceneInfo
    {
        const char* id = "";
        const char* name = "";
        const char* nameDe = "";
        const char* description = "";
        std::array<ParamInfo, numSceneParams> params {};
    };

    enum class Quality { low = 0, medium = 1, high = 2, ultra = 3 };

    struct FrameContext
    {
        double time = 0.0;          // Szenenzeit (s)
        float dt = 1.0f / 60.0f;    // Schritt seit dem letzten Bild dieser Szene
        int width = 0, height = 0;  // Größe des HDR-Ziels
        int frame = 0;
        const AudioFeatures* features = nullptr;
        std::array<float, numSceneParams> params {};
        float intensity = 1.0f;     // globale Audio-Stärke 0..2
        float speed = 1.0f;         // globale Geschwindigkeit 0..2
        float beatSync = 0.5f;      // wie stark Szenen auf den Takt einrasten
        GLuint paletteTex = 0, spectrumTex = 0;
        Quality quality = Quality::high;
        const Caps* caps = nullptr;
        Media* media = nullptr;
        uint32_t seed = 1;
        /** Eigene Uniforms der Szene aus dem Schema (Name, Anzahl 1/3, Werte). */
        struct Uniform { std::string name; int count = 1; float v[4] {}; };
        const std::vector<Uniform>* extras = nullptr;
        GLuint textTex = 0;          // Text als Streifen (2048 x 256, R = Deckung) für Szenen, die ihn einbinden
        float textOn = 0.0f;

        /** Gemeinsame Uniforms (uTime, uKick, uSpectrum, uPalette …) setzen; Texturen auf Einheiten 14/15. */
        void apply (gl::Program&) const;
        float kick() const     { return features->kick * intensity; }
        float p (int i) const  { return params[(size_t) i]; }
    };

    class Scene
    {
    public:
        virtual ~Scene() = default;
        virtual const SceneInfo& info() const = 0;
        /** Shader/Puffer anlegen (Kontext aktuell). false + error = Szene nicht verfügbar. */
        virtual bool init (const Caps&, juce::String& error) = 0;
        /** Simulationen/Kamera auf Anfang. */
        virtual void reset (uint32_t seed) = 0;
        /** Uhren vorspulen, als liefe die Szene schon so lange (Langzeit-Tests). */
        virtual void advanceClock (double /*seconds*/) {}
        /** In das gebundene HDR-Ziel zeichnen (target ist gebunden, Viewport gesetzt). */
        virtual void render (const FrameContext&, gl::Target& target) = 0;
        virtual void release() = 0;
        /** Interne Auflösungs-Skalierung für die Qualität (schwere Szenen rendern kleiner und werden hochskaliert). */
        virtual float resolutionScale (Quality q) const   { return q == Quality::low ? 0.5f : q == Quality::medium ? 0.75f : 1.0f; }
    };

    // Register (Scenes.cpp): eingebaute Szenen + installierte Pakete; Indizes bleiben stabil
    struct SceneManifest;
    int numScenes();
    const SceneInfo& sceneInfo (int index);
    const SceneManifest& sceneManifest (int index);
    bool sceneAvailable (int index);
    void setSceneAvailable (int index, bool available);
    std::unique_ptr<Scene> createScene (int index);
    /** Szene aus einem Manifest (Paket-Ordner in manifest.directory) aufnehmen; Update ersetzt. -1 + error bei Fehler. */
    int registerScene (const SceneManifest&, juce::String& error);
    /** Alle Unterordner mit scene.json aufnehmen. Rückgabe: Zahl der aufgenommenen Szenen. */
    int loadScenesFrom (const juce::File& directory, juce::StringArray* errors = nullptr);
}
