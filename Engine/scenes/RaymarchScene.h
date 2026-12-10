#pragma once

// FH Visuals Engine: gemeinsame Grundlage der Raymarching-Szenen (Flug, Kick-Verformung, Phasen).
//
// Endlos ohne Präzisionsverlust: alle Uhren laufen in double auf der CPU; an den Shader gehen nur umgebrochene
// Werte. Die Flugkoordinate uFlight wird an der Weltperiode der Szene umgebrochen (die Welt wiederholt sich dort
// exakt, der Sprung ist unsichtbar); Winkel-Phasen uPhase.xyzw an 2π.
//
// Einheitliche Regler (wie "Deep Fold"): 0 Tempo, 1 Form, 2 Kick-Verformung, 3 Drehung, 4 Leuchten, 5 Dunst,
// 6 Detail, 7 Farbversatz. Der Shader liest außerdem uP[] direkt.

#include "SceneCommon.h"

namespace fhvis
{
    struct RaymarchDef
    {
        SceneInfo info;
        const char* shader = "";
        double worldPeriod = 64.0;        // Flugkoordinate: exakte Periode der Welt
        float minSpeed = 0.1f, maxSpeed = 2.0f;
        float phaseSpeeds[4] { 0.05f, 0.13f, 0.31f, 1.0f };   // rad/s bei Tempo 1
        float scale[4] { 0.5f, 0.7f, 1.0f, 1.5f };            // interne Auflösung je Qualität
        int steps[4] { 80, 120, 170, 260 };
    };

    class RaymarchScene : public Scene
    {
    public:
        explicit RaymarchScene (RaymarchDef d) : def (std::move (d)) {}
        const SceneInfo& info() const override   { return def.info; }
        bool init (const Caps&, juce::String& error) override;
        void reset (uint32_t seed) override;
        void advanceClock (double seconds) override;
        void render (const FrameContext&, gl::Target&) override;
        void release() override   { prog.release(); }
        float resolutionScale (Quality q) const override   { return def.scale[(int) q]; }

    private:
        RaymarchDef def;
        gl::Program prog;
        double flight = 0.0, phase[4] {}, colour = 0.0, beatCount = 0.0;
        float morph = 0.0f, boost = 0.0f, roll = 0.0f, flash = 0.0f, bassSm = 0.0f, highSm = 0.0f, tonalSm = 0.0f, noteEnv = 0.0f;
        int lastKick = -1;
    };

    inline double wrapPeriod (double v, double period)   { return wrapTo (v, period); }
}
