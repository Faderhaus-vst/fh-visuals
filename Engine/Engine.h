#pragma once

// FH Visuals Engine – öffentliche Schnittstelle (siehe ENGINE.md).
//
//   fhvis::GlContext ctx;  ctx.create();                  // oder ein eigener Kontext (GL >= 3.3), aktuell auf diesem Thread
//   fhvis::Engine engine;  engine.init ({}, error);
//   engine.setScene (0, 0.0f);  engine.setParam (2, 0.7f);  engine.setGlobals (g);
//   pro Bild:  engine.setFeatures (extractor.current());   // AudioFeatures (FeatureExtractor + BeatClock)
//              engine.render (frameIndex / fps, 1920, 1080);
//              engine.blitTo (fbo, w, h)  oder  engine.readPixels (bgra)  oder  engine.outputTexture()
//
// Deterministisch: gleiche Optionen + gleiche Folge von Aufrufen (Setter, render mit denselben Zeiten) → gleiche Pixel
// (auf derselben GPU/Treiber). Simulationen hängen von allen vorigen Bildern ab: Bild N = Bilder 0..N der Reihe nach.

#include "Gl.h"
#include "Scene.h"
#include "AudioFeatures.h"
#include "Media.h"
#include <memory>
#include <vector>

namespace fhvis
{
    struct Globals
    {
        int palette = 2;
        float paletteFade = 1.5f;    // Sekunden für Palettenwechsel
        float hueShift = 0.0f;       // Umdrehungen (0..1)
        float intensity = 1.0f;      // Audio-Reaktion 0..2
        float speed = 1.0f;          // Bewegung 0..2
        float beatSync = 0.5f;       // Takt-Einrasten 0..1
        float bloom = 0.6f;          // 0..1
        float grain = 0.25f;         // 0..1
        float exposure = 0.0f;       // Blendenstufen -3..+3
        float flash = 0.35f;         // Helligkeits-Puls auf dem Kick 0..1
        float aberration = 0.3f;     // Farbsäume 0..1
        float vignette = 0.5f;       // 0..1
        float blackout = 0.0f;       // 1 = schwarz (Ausblenden)
        float strobe = 0.0f;         // 0..1 Stroboskop auf dem Schlag
        // Reaktion je Stem 0..2 (1 = normal): Drums → Stöße/Blitze, Bass → Größe/Tiefe, Melodie → Form/Glow/Farbe
        float drums = 1.0f, bass = 1.0f, melody = 1.0f;
        bool pitchColour = true;     // Farbe folgt der Tonart
    };

    /** Text über der Szene (und in Szenen mit "text3d" als Teil der Animation). */
    struct TextOverlay
    {
        enum class Position { centre = 0, top, bottom, lowerThird };
        enum class Animation { none = 0, beatFade, pulse, typewriter, scroll };
        bool enabled = false;
        bool integrate = false;      // in die Szene einbinden (wenn sie es kann)
        juce::String text, font { "Arial" };
        bool bold = true;
        float size = 0.12f;          // Anteil der Bildhöhe
        Position position = Position::bottom;
        Animation animation = Animation::beatFade;
        juce::Colour colour { 0xffffffff };
        float opacity = 0.9f;
        bool operator== (const TextOverlay& o) const
        {
            return enabled == o.enabled && integrate == o.integrate && text == o.text && font == o.font && bold == o.bold && size == o.size
                && position == o.position && animation == o.animation && colour == o.colour && opacity == o.opacity;
        }
        bool operator!= (const TextOverlay& o) const   { return ! (*this == o); }
    };

    class Engine
    {
    public:
        struct Options
        {
            Quality quality = Quality::high;
            bool allowCompute = true;    // false: Rückfallebene wie ohne GL 4.3 (Test)
            uint32_t seed = 1;
        };

        Engine();
        ~Engine();

        /** GL-Kontext muss aktuell sein (GL >= 3.3). */
        bool init (const Options&, juce::String& error);
        void shutdown();
        bool isReady() const          { return ready; }
        const Caps& caps() const      { return glCaps; }

        void setQuality (Quality q)   { options.quality = q; }
        Quality quality() const       { return options.quality; }

        // Szenen
        static int sceneCount();
        static const SceneInfo& sceneInfo (int index);
        static int sceneIndex (const juce::String& id);
        static const SceneManifest& sceneManifest (int index);
        /** Eigene Uniform einer Szene (aus dem Schema): count 1 = float, 3 = vec3. */
        void setSceneUniform (int sceneIdx, const juce::String& name, int count, const float* values);
        void setTextOverlay (const TextOverlay&);
        void setScene (int index, float fadeSeconds);
        int scene() const             { return current; }
        bool isTransitioning() const  { return previous >= 0; }

        /** Regler der aktuellen Szene (0..1), Slot 0..7. Jede Szene merkt sich ihre Werte. */
        void setParam (int slot, float value);
        void setSceneParam (int sceneIdx, int slot, float value);
        float param (int sceneIdx, int slot) const;

        void setGlobals (const Globals&);
        const Globals& globals() const   { return glob; }

        void setFeatures (const AudioFeatures& f)   { feats = f; }

        Media& media()                { return mediaStore; }

        /** Simulationen und Uhren zurücksetzen (z.B. vor einem Offline-Export). */
        void reset (uint32_t seed, double clockOffsetSeconds = 0.0);

        /** Ein Bild rendern (time in Sekunden, steigend). Ergebnis im internen RGBA8-Ziel der Größe width x height. */
        void render (double time, int width, int height);

        GLuint outputTexture() const   { return output.tex(); }
        GLuint outputFramebuffer() const { return output.fbo; }
        int outputWidth() const        { return output.w; }
        int outputHeight() const       { return output.h; }
        /** Ausgabe in ein Framebuffer (0 = Fenster) skalieren; letterbox = Seitenverhältnis halten. */
        void blitTo (GLuint fbo, int width, int height, bool letterbox = true);
        /** BGRA, Zeilen von oben nach unten. */
        bool readPixels (std::vector<uint8_t>& bgraTopDown);

        int framesRendered() const     { return frameCounter; }
        const juce::String& lastError() const { return error; }

    private:
        struct SceneSlot
        {
            std::unique_ptr<Scene> scene;
            bool initialised = false, failed = false;
            std::array<float, numSceneParams> params {};
            double lastTime = -1.0;
            const SceneInfo* infoPtr = nullptr;   // ändert sich bei einem Update der Szene → neu anlegen
            std::vector<FrameContext::Uniform> extras;
        };
        void syncSlots();
        void updateText();

        bool ensureScene (int index);
        void renderScene (int index, double time, float dt, gl::Target& hdr);
        void updatePalette (float dt);
        void uploadSpectrum();
        void bloomPass (gl::Target& src);
        void composite (gl::Target& src);

        Options options;
        Caps glCaps;
        bool ready = false;
        juce::String error;
        std::vector<SceneSlot> slots;
        int current = 0, previous = -1;
        float fade = 1.0f, fadeTime = 1.0f;
        Globals glob;
        AudioFeatures feats;
        Media mediaStore;

        // Palette
        int palFrom = 2, palTo = 2;
        float palMix = 1.0f;
        gl::Texture paletteTex, spectrumTex;
        std::vector<float> paletteData;

        // Puffer
        gl::Target hdrA, hdrB, hdrMix, output;
        std::vector<std::unique_ptr<gl::Target>> bloomDown;
        gl::Program progBlend, progPrefilter, progDown, progUp, progComposite, progBlit;

        TextOverlay textWanted, textShown;
        bool textDirty = false;
        gl::Texture textFull, textStrip;
        gl::Program progText;
        juce::Rectangle<float> textBox;

        double lastTime = -1.0, clockOffset = 0.0;
        int frameCounter = 0;
        float flashEnv = 0.0f;
        uint32_t seed = 1;
    };
}
