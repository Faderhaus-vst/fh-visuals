// Szene "Coral Script": Wachstumsmuster (Gray-Scott-Reaktion-Diffusion auf der GPU), als glänzendes Relief
// beleuchtet. Muster wandern durch Bereiche (Korallen, Labyrinth, Zellteilung); der Kick setzt neue Keime,
// die Wachstumsfront leuchtet. Läuft endlos (Torus, Musterkarte und Kamera periodisch).

#include "SceneCommon.h"
#include "RaymarchScene.h"
#include "../Shaders.h"

namespace fhvis
{
    namespace
    {
        const SceneInfo info {
            "coral", "Coral Script", "Korallenschrift", "Reaction-diffusion growth patterns as a lit relief",
            {{
                { "speed",  "Growth speed", "Wachstum",      0.55f },
                { "shape",  "Pattern",      "Muster",        0.45f },
                { "seed",   "Kick seeds",   "Kick-Keime",    0.55f },
                { "drift",  "Drift",        "Drift",         0.35f },
                { "glow",   "Front glow",   "Front-Leuchten",0.55f },
                { "relief", "Relief",       "Relief",        0.55f },
                { "zoom",   "Zoom",         "Zoom",          0.40f },
                { "colour", "Colour shift", "Farbversatz",   0.20f },
            }}
        };

        class CoralScene : public Scene
        {
        public:
            const SceneInfo& info() const override   { return fhvis::info; }

            bool init (const Caps&, juce::String& error) override
            {
                const auto vs = fullscreenVertexShader();
                return pStep.build ("coral_step", vs, shaders::get ("coral_step"), error)
                    && pInit.build ("coral_init", vs, shaders::get ("coral_init"), error)
                    && pShow.build ("coral_display", vs, shaders::get ("coral_display"), error);
            }

            void reset (uint32_t s) override
            {
                seed = s;
                needsInit = true;
                drift = 0.0; pan = 0.0; angle = 0.0; colour = 0.0; frontA = 0.0; frontB = 0.5;
                lastKick = -1;
                seedIndex = 0;
            }

            void advanceClock (double seconds) override
            {
                drift += seconds * 0.01; pan += seconds * 0.004; angle += seconds * 0.01;
                frontA = wrapTo (frontA + seconds / 45.0, 1.0); frontB = wrapTo (frontB + seconds / 70.0, 1.0);
            }

            void render (const FrameContext& ctx, gl::Target& target) override
            {
                const auto& f = *ctx.features;
                const int q = (int) ctx.quality;
                const int simH = q == 0 ? 288 : q == 1 ? 384 : q == 2 ? 512 : 720;
                const int simW = simH * 16 / 9;
                if (state.ensure (simW, simH, GL_RG32F, true, 1, true) || needsInit)
                {
                    for (auto* t : { &state.a, &state.b })
                    {
                        t->bind();
                        pInit.use();
                        ctx.apply (pInit);
                        gl::drawFullscreen();
                    }
                    needsInit = false;
                    lastKick = f.kickCount;
                }

                const double dt = ctx.dt * ctx.speed;
                drift = wrapPeriod (drift + dt * 0.01 * (0.3 + 2.0 * ctx.p (3)), 6.283185307179586);
                pan = wrapPeriod (pan + dt * 0.004 * (0.3 + 2.0 * ctx.p (3)), 1.0);
                angle = wrapPeriod (angle + dt * 0.01 * (ctx.p (3) - 0.3), 6.283185307179586);

                // Auflöse-Fronten: ein Durchgang alle ~45 s bzw. ~70 s (schneller mit "Drift")
                const double fs = 0.6 + 1.2 * ctx.p (3);
                frontA = wrapTo (frontA + dt * fs / 45.0, 1.0);
                frontB = wrapTo (frontB + dt * fs / 70.0, 1.0);

                // Keime auf dem Kick (deterministisch)
                float seedX = 0.0f, seedY = 0.0f, seedR = 0.0f, seedW = 0.0f;
                if (f.kickCount != lastKick)
                {
                    Rng r (seed * 131u + (uint32_t) f.kickCount * 2246822519u);
                    seedX = r.uniform(); seedY = r.uniform();
                    seedR = 0.01f + 0.03f * ctx.p (2) * (0.5f + f.kickEnv);
                    seedW = ctx.p (2) > 0.01f ? 0.9f : 0.0f;
                    lastKick = f.kickCount;
                }

                const int iters = (int) std::lround ((4 + 14 * ctx.p (0)) * (0.6 + 0.8 * f.mid * ctx.intensity) * ctx.speed);
                pStep.use();
                ctx.apply (pStep);
                pStep.set ("uTexel", 1.0f / simW, 1.0f / simH);
                pStep.set ("uFeedShift", (ctx.p (1) - 0.5f) * 0.012f);
                pStep.set ("uKillShift", (ctx.p (1) - 0.5f) * 0.003f);
                pStep.set ("uRegion", 0.85f);
                pStep.set ("uDrift", (float) std::cos (drift) * 1.2f, (float) std::sin (drift) * 1.2f);
                // Radierer zieht eine Lissajous-Bahn (periodisch) – dahinter wächst das Muster neu
                pStep.set ("uFront", (float) frontA, (float) frontB);
                pStep.set ("uFrontW", 0.05f);
                pStep.set ("uEraser", (float) wrapTo (0.5 + 0.45 * std::sin (drift * 3.0), 1.0), (float) wrapTo (0.5 + 0.45 * std::sin (drift * 2.0 + 1.0), 1.0), 0.3f);
                for (int i = 0; i < std::max (1, iters); ++i)
                {
                    state.write().bind();
                    pStep.tex ("uState", 0, state.read().tex());
                    pStep.set ("uSeedPt", seedX, seedY, seedR, i == 0 ? seedW : 0.0f);
                    gl::drawFullscreen();
                    state.swap();
                }

                target.bind();
                pShow.use();
                ctx.apply (pShow);
                pShow.tex ("uState", 0, state.read().tex());
                pShow.set ("uTexel", 1.0f / simW, 1.0f / simH);
                pShow.set ("uPan", (float) pan, (float) (pan * 0.618));
                pShow.set ("uZoom", 0.8f + 1.6f * ctx.p (6) + 0.08f * ctx.kick());
                pShow.set ("uAngle", (float) angle);
                pShow.set ("uRelief", 6.0f + 30.0f * ctx.p (5));
                pShow.set ("uColShiftC", ctx.p (7));
                pShow.set ("uGlowC", ctx.p (4) * 1.6f);
                gl::drawFullscreen();
            }

            void release() override
            {
                pStep.release(); pInit.release(); pShow.release();
                state.release();
            }

            float resolutionScale (Quality) const override   { return 1.0f; }

        private:
            gl::Program pStep, pInit, pShow;
            gl::PingPong state;
            uint32_t seed = 1;
            bool needsInit = true;
            double drift = 0.0, pan = 0.0, angle = 0.0, colour = 0.0, frontA = 0.0, frontB = 0.5;
            int lastKick = -1, seedIndex = 0;
        };
    }

    std::unique_ptr<Scene> makeCoralScene()   { return std::make_unique<CoralScene>(); }
}
