// Szene "Deep Fold": Flug durch einen gefalteten Fraktal-Tunnel (Raymarching).
// Box-/Kugelfaltung mit fester Verschiebung, entlang z wiederholt, ein Tunnel wird freigeschnitten.
// Der Kick schiebt die Faltung (die Architektur atmet), Bass treibt den Flug, Höhen lassen Adern leuchten.

#include "SceneCommon.h"
#include "../Shaders.h"

namespace fhvis
{
    namespace
    {
        const SceneInfo info {
            "fractal", "Deep Fold", "Tiefenfalte", "Raymarched fractal flight; the kick reshapes the architecture",
            {{
                { "speed",  "Flight speed", "Fluggeschwindigkeit", 0.45f },
                { "shape",  "Shape",        "Form",                0.45f },
                { "morph",  "Synth morph",  "Synth-Verformung",    0.55f },
                { "twist",  "Twist",        "Drehung",             0.35f },
                { "glow",   "Veins",        "Adern",               0.55f },
                { "fog",    "Haze",         "Dunst",               0.45f },
                { "detail", "Detail",       "Detail",              0.70f },
                { "colour", "Colour shift", "Farbversatz",         0.30f },
            }}
        };



        class FractalScene : public Scene
        {
        public:
            const SceneInfo& info() const override   { return fhvis::info; }

            bool init (const Caps&, juce::String& error) override
            {
                return prog.build ("fractal", fullscreenVertexShader(), shaders::get ("fractal"), error);
            }

            void reset (uint32_t seed) override
            {
                Rng r (seed);
                z = r.range (0.0f, 200.0f);
                rollPhase = 0.0;
                morph = 0.0f; tonalSm = 0.0f; noteEnv = 0.0f; foldSmooth = 0.0f; roll = 0.0f; colourDrift = 0.0f; speedBoost = 0.0f;
            }

            void render (const FrameContext& ctx, gl::Target&) override
            {
                const auto& f = *ctx.features;
                const float dt = ctx.dt;
                const float k = ctx.kick();

                // Flug: Grundtempo + Bass, Kick gibt kurzen Schub
                speedBoost = std::max (speedBoost * std::exp (-dt / 0.35f), k);
                const float base = 0.08f + 0.9f * ctx.p (0) * ctx.p (0);
                z = wrapTo (z + dt * ctx.speed * base * (1.0f + 0.6f * f.bass * ctx.intensity + 1.6f * speedBoost * ctx.beatSync + 0.4f * speedBoost), 1024.0);

                // Synth/Melodie verformt die Falten, das Schlagzeug gibt nur Schub/Blitz
                tonalSm = smoothTo (tonalSm, f.tonal * ctx.intensity, dt, 0.2f);
                noteEnv = std::max (noteEnv * std::exp (-dt / 0.35f), f.note * ctx.intensity);
                const float morphTarget = ctx.p (2) * (1.1f * tonalSm + 0.5f * noteEnv);
                morph = smoothTo (morph, morphTarget, dt, morphTarget > morph ? 0.08f : 0.45f);
                roll = smoothTo (roll, (float) std::sin (rollPhase) * 0.5f + (f.mid - 0.4f) * 0.3f * ctx.intensity, dt, 0.8f);
                colourDrift = wrapTo (colourDrift + dt * 0.004f * ctx.speed, 1.0);
                rollPhase = wrapTo (rollPhase + dt * 0.13, 6.283185307179586);

                auto tri = [] (double zz) { return (float) (512.0 - std::abs (wrapTo (zz, 1024.0) - 512.0)); };
                auto path = [tri] (double zw) { const float zz = tri (zw); return Vec3 { std::sin (zz * 0.071f) * 2.6f + std::sin (zz * 0.023f + 1.3f) * 3.1f,
                                                         std::cos (zz * 0.053f) * 1.9f + std::sin (zz * 0.031f) * 1.2f, (float) zw }; };
                const Vec3 cam = path (z);
                const Vec3 ahead = path (z + 0.8);
                const Vec3 fwd = normalize (ahead - cam);
                Vec3 up0 { std::sin (roll), std::cos (roll), 0.0f };
                const Vec3 right = normalize (cross (fwd, up0));
                const Vec3 up = cross (right, fwd);

                const int q = (int) ctx.quality;
                const int steps = q == 0 ? 90 : q == 1 ? 130 : q == 2 ? 180 : 260;
                const int iter = 5 + (int) std::lround (ctx.p (6) * 4.0f);

                prog.use();
                ctx.apply (prog);
                prog.set ("uCam", cam.x, cam.y, cam.z);
                prog.set ("uFwd", fwd.x, fwd.y, fwd.z);
                prog.set ("uRight", right.x, right.y, right.z);
                prog.set ("uUp", up.x, up.y, up.z);
                prog.set ("uFold", 0.05f + ctx.p (3) * 0.25f + morph * 0.06f);
                prog.set ("uScale", 1.05f + ctx.p (1) * 0.3f + morph * 0.12f);
                prog.set ("uMorph", morph);
                prog.set ("uTwistA", (ctx.p (3) - 0.2f) * 2.0f);
                prog.set ("uVeins", ctx.p (4) * 1.5f);
                prog.set ("uHaze", ctx.p (5));
                prog.set ("uColShift", ctx.p (7) + (float) colourDrift);
                prog.set ("uFov", 1.35f - 0.25f * speedBoost * ctx.beatSync);
                prog.set ("uSteps", steps);
                prog.set ("uIter", iter);
                gl::drawFullscreen();
            }

            void advanceClock (double s) override   { z = wrapTo (z + s * 0.3, 1024.0); colourDrift = wrapTo (colourDrift + s * 0.004, 1.0); rollPhase = wrapTo (rollPhase + s * 0.13, 6.283185307179586); }

            void release() override   { prog.release(); }

            float resolutionScale (Quality q) const override
            {
                return q == Quality::low ? 0.5f : q == Quality::medium ? 0.7f : q == Quality::high ? 1.0f : 1.5f;
            }

        private:
            gl::Program prog;
            double z = 0.0, colourDrift = 0.0, rollPhase = 0.0;
            float morph = 0.0f, tonalSm = 0.0f, noteEnv = 0.0f, foldSmooth = 0.0f, roll = 0.0f, speedBoost = 0.0f;
        };
    }

    std::unique_ptr<Scene> makeFractalScene()   { return std::make_unique<FractalScene>(); }
}
