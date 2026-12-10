// Szene "Ink Storm": Rauch/Tinte als GPU-Strömungssimulation (stabile Fluide, Fragment-Shader, läuft ab GL 3.3).
// Dauernde Quellen kreisen (Bänder steuern Menge/Farbe), der Kick rührt mit Wirbel-Stößen um, Bass treibt Auftrieb.
// Farbstoff speichert Dichte + Paletten-Koordinate, damit Palettenwechsel auch bestehenden Rauch umfärben.

#include "SceneCommon.h"
#include "../Shaders.h"

namespace fhvis
{
    namespace
    {
        const SceneInfo info {
            "fluid", "Ink Storm", "Tintensturm", "GPU smoke/fluid simulation; the kick stirs it",
            {{
                { "swirl",  "Swirl",        "Wirbel",        0.55f },
                { "stir",   "Kick stir",    "Kick-Rühren",   0.60f },
                { "emit",   "Flow",         "Zufluss",       0.50f },
                { "fade",   "Linger",       "Nachhall",      0.55f },
                { "rise",   "Rise",         "Auftrieb",      0.35f },
                { "light",  "Light",        "Licht",         0.65f },
                { "glow",   "Ember",        "Glut",          0.50f },
                { "colour", "Colour shift", "Farbversatz",   0.20f },
            }}
        };

        class FluidScene : public Scene
        {
        public:
            const SceneInfo& info() const override   { return fhvis::info; }

            bool init (const Caps&, juce::String& error) override
            {
                const auto vs = fullscreenVertexShader();
                return pSplat.build ("fluid_splat", vs, shaders::get ("fluid_splat"), error)
                    && pAdvect.build ("fluid_advect", vs, shaders::get ("fluid_advect"), error)
                    && pCurl.build ("fluid_curl", vs, shaders::get ("fluid_curl"), error)
                    && pVort.build ("fluid_vorticity", vs, shaders::get ("fluid_vorticity"), error)
                    && pDiv.build ("fluid_divergence", vs, shaders::get ("fluid_divergence"), error)
                    && pPressure.build ("fluid_pressure", vs, shaders::get ("fluid_pressure"), error)
                    && pGrad.build ("fluid_gradient", vs, shaders::get ("fluid_gradient"), error)
                    && pScale.build ("fluid_scale", vs, shaders::get ("fluid_scale"), error)
                    && pDisplay.build ("fluid_display", vs, shaders::get ("fluid_display"), error);
            }

            void reset (uint32_t s) override
            {
                seed = s;
                needsClear = true;
                emitPhase = 0.0;
                lastKickCount = -1;
                timeSim = 0.0;
            }

            void render (const FrameContext& ctx, gl::Target& target) override
            {
                const int q = (int) ctx.quality;
                const int simH = q == 0 ? 192 : q == 1 ? 256 : q == 2 ? 360 : 480;
                const int dyeH = q == 0 ? 432 : q == 1 ? 720 : q == 2 ? 1080 : 1440;
                const float aspect = (float) ctx.width / (float) std::max (1, ctx.height);
                const int simW = std::max (16, (int) std::lround (simH * aspect)), dyeW = std::max (16, (int) std::lround (dyeH * aspect));

                bool fresh = vel.ensure (simW, simH, GL_RG16F, true);
                fresh |= pressure.ensure (simW, simH, GL_R16F, true);
                fresh |= dye.ensure (dyeW, dyeH, GL_RGBA16F, true);
                fresh |= divergence.ensure (simW, simH, GL_R16F, false);
                fresh |= curl.ensure (simW, simH, GL_R16F, false);
                if (fresh || needsClear)
                {
                    vel.clear(); pressure.clear(); dye.clear(); divergence.clear(); curl.clear();
                    needsClear = false;
                    lastKickCount = ctx.features->kickCount;
                }

                const float dt = juce::jlimit (1.0f / 240.0f, 1.0f / 30.0f, ctx.dt) * ctx.speed;
                timeSim += dt;
                step (ctx, dt, simW, simH, aspect);

                target.bind();
                pDisplay.use();
                ctx.apply (pDisplay);
                pDisplay.tex ("uDye", 0, dye.read().tex());
                pDisplay.set ("uDyeTexel", 1.0f / (float) dyeW, 1.0f / (float) dyeH);
                pDisplay.set ("uLight", ctx.p (5));
                pDisplay.set ("uColShift", ctx.p (7));
                pDisplay.set ("uDensityGain", 1.0f);
                gl::drawFullscreen();
            }

            void advanceClock (double s) override   { timeSim += s; emitPhase += s * 0.5; }

            void release() override
            {
                for (auto* p : { &pSplat, &pAdvect, &pCurl, &pVort, &pDiv, &pPressure, &pGrad, &pScale, &pDisplay })
                    p->release();
                vel.release(); pressure.release(); dye.release(); divergence.release(); curl.release();
            }

            float resolutionScale (Quality) const override   { return 1.0f; }

        private:
            void splat (gl::PingPong& pp, float x, float y, float radius, float aspect, int mode, float a, float b, float c, float d)
            {
                pp.write().bind();
                pSplat.use();
                pSplat.tex ("uTarget", 0, pp.read().tex());
                pSplat.set ("uPoint", x, y);
                pSplat.set ("uValue", a, b, c, d);
                pSplat.set ("uRadius", radius);
                pSplat.set ("uAspect", aspect);
                pSplat.set ("uMode", mode);
                gl::drawFullscreen();
                pp.swap();
            }

            void scale (gl::PingPong& pp, float r, float g, float b, float a)
            {
                pp.write().bind();
                pScale.use();
                pScale.tex ("uSource", 0, pp.read().tex());
                pScale.set ("uMul", r, g, b, a);
                gl::drawFullscreen();
                pp.swap();
            }

            void step (const FrameContext& ctx, float dt, int simW, int simH, float aspect)
            {
                const auto& f = *ctx.features;
                const float inten = ctx.intensity;
                const float tx = 1.0f / (float) simW, ty = 1.0f / (float) simH;

                // --- dauernde Quellen: drei kreisende Düsen, Menge nach Band, Farbe aus Palette
                emitPhase += dt * (0.25f + 0.6f * f.mid * inten);
                const float flow = ctx.p (2);
                for (int i = 0; i < 3; ++i)
                {
                    const double ph = emitPhase * (0.7 + 0.23 * i) + i * 2.094;   // double: über Stunden genau
                    const float x = 0.5f + 0.32f * std::cos (ph) * (0.8f + 0.2f * std::sin (ph * 0.37f));
                    const float y = 0.42f + 0.26f * std::sin (ph * 1.3f);
                    const float band = f.bands[(size_t) (i * 2 + 1)];
                    const float amount = flow * dt * (0.5f + 2.6f * band * inten);
                    const float coord = 0.22f + 0.16f * (float) i + 0.1f * f.high;
                    const float dirA = ph + 1.57f;
                    const float push = 420.0f * flow * (0.5f + band * inten);
                    splat (vel, x, y, 0.0006f, aspect, 1, 60.0f * band, 0.0f, std::cos (dirA) * push, std::sin (dirA) * push);
                    splat (dye, x, y, 0.0004f + 0.0008f * band, aspect, 0, amount, amount * coord, 0.0f, 0.0f);
                }

                // --- Kick: Wirbel-Stöße an zufälligen Stellen (deterministisch aus dem Kick-Zähler)
                if (f.kickCount != lastKickCount)
                {
                    const int n = juce::jlimit (0, 4, f.kickCount - lastKickCount);
                    for (int k = 0; k < n; ++k)
                    {
                        Rng r (seed * 31u + (uint32_t) (f.kickCount - k) * 2654435761u);
                        const int bursts = 2 + (int) (r.uniform() * 2.0f);
                        const float strength = ctx.p (1) * inten * (0.6f + 0.6f * f.kickEnv);
                        for (int b = 0; b < bursts; ++b)
                        {
                            // Strahl (Dipol): nach der Projektion bleibt ein Wirbelpaar → Pilzwolken, Fäden
                            const float x = r.range (0.18f, 0.82f), y = r.range (0.2f, 0.8f);
                            const float ang = r.range (0.0f, 6.2831853f);
                            const float sp = 2600.0f * strength;
                            splat (vel, x, y, 0.0025f, aspect, 1, 0.0f, (r.uniform() - 0.5f) * 600.0f * strength, std::cos (ang) * sp, std::sin (ang) * sp);
                            const float coord = r.range (0.45f, 0.8f);
                            const float amt = 0.8f * strength;
                            splat (dye, x, y, 0.0009f, aspect, 0, amt, amt * coord, amt * ctx.p (6) * 1.5f, 0.0f);
                        }
                    }
                    lastKickCount = f.kickCount;
                }

                // --- Wirbelstärke + Auftrieb
                curl.bind();
                pCurl.use();
                pCurl.tex ("uVelocity", 0, vel.read().tex());
                pCurl.set ("uTexel", tx, ty);
                gl::drawFullscreen();

                vel.write().bind();
                pVort.use();
                ctx.apply (pVort);
                pVort.tex ("uVelocity", 0, vel.read().tex());
                pVort.tex ("uCurl", 1, curl.tex());
                pVort.tex ("uDye", 2, dye.read().tex());
                pVort.set ("uTexel", tx, ty);
                pVort.set ("uCurlStrength", 5.0f + 30.0f * ctx.p (0) * (0.7f + 0.6f * f.bass * inten));
                pVort.set ("uDt", dt);
                pVort.set ("uBuoyancy", 260.0f * ctx.p (4) * (0.6f + f.bass * inten));
                pVort.set ("uTime2", (float) wrapTo (timeSim, loopPeriod));
                setLoopTime (pVort, timeSim);
                pVort.set ("uTurb", 500.0f * ctx.p (0) * (0.4f + 0.8f * f.mid * inten));
                gl::drawFullscreen();
                vel.swap();

                // --- Druck (warmer Start: alter Druck abgeschwächt)
                divergence.bind();
                pDiv.use();
                pDiv.tex ("uVelocity", 0, vel.read().tex());
                pDiv.set ("uTexel", tx, ty);
                gl::drawFullscreen();

                scale (pressure, 0.8f, 0.8f, 0.8f, 0.8f);
                pPressure.use();
                pPressure.set ("uTexel", tx, ty);
                const int iters = ctx.quality == Quality::low ? 16 : ctx.quality == Quality::ultra ? 40 : 26;
                for (int i = 0; i < iters; ++i)
                {
                    pressure.write().bind();
                    pPressure.tex ("uPressure", 0, pressure.read().tex());
                    pPressure.tex ("uDivergence", 1, divergence.tex());
                    gl::drawFullscreen();
                    pressure.swap();
                }

                vel.write().bind();
                pGrad.use();
                pGrad.tex ("uPressure", 0, pressure.read().tex());
                pGrad.tex ("uVelocity", 1, vel.read().tex());
                pGrad.set ("uTexel", tx, ty);
                gl::drawFullscreen();
                vel.swap();

                // --- Transport
                vel.write().bind();
                pAdvect.use();
                pAdvect.tex ("uVelocity", 0, vel.read().tex());
                pAdvect.tex ("uSource", 1, vel.read().tex());
                pAdvect.set ("uSimTexel", tx, ty);
                pAdvect.set ("uDt", dt);
                pAdvect.set ("uDissipation", 0.25f);
                gl::drawFullscreen();
                vel.swap();

                dye.write().bind();
                pAdvect.tex ("uVelocity", 0, vel.read().tex());
                pAdvect.tex ("uSource", 1, dye.read().tex());
                pAdvect.set ("uDissipation", 0.05f + 1.4f * (1.0f - ctx.p (3)) * (1.0f - ctx.p (3)));
                gl::drawFullscreen();
                dye.swap();

                // Glut (Kanal b) klingt schnell ab
                scale (dye, 1.0f, 1.0f, std::exp (-dt / 0.22f), 1.0f);
            }

            gl::Program pSplat, pAdvect, pCurl, pVort, pDiv, pPressure, pGrad, pScale, pDisplay;
            gl::PingPong vel, pressure, dye;
            gl::Target divergence, curl;
            uint32_t seed = 1;
            bool needsClear = true;
            double emitPhase = 0.0, timeSim = 0.0;
            int lastKickCount = -1;
        };
    }

    std::unique_ptr<Scene> makeFluidScene()   { return std::make_unique<FluidScene>(); }
}
