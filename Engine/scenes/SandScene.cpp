// Szene "Sand Choir": Chladni-Figuren. Sandkörner auf einer schwingenden Metallplatte wandern zu den Knotenlinien;
// der Schwingungsmodus (n, m) wechselt im Takt und folgt der Tonart/dem Akkord (Synth), die Platte schwingt mit
// der Melodie, Kick/Snare schütteln sie.

#include "SceneCommon.h"
#include "RaymarchScene.h"
#include "../Shaders.h"

namespace fhvis
{
    namespace
    {
        const SceneInfo info {
            "sand", "Sand Choir", "Sandchor", "Chladni figures: sand on a vibrating plate",
            {{
                { "modes",  "Mode range",   "Modenbereich",  0.45f },
                { "change", "Mode change",  "Modenwechsel",  0.55f },
                { "shake",  "Kick shake",   "Kick-Schütteln",0.55f },
                { "orbit",  "Orbit",        "Umlauf",        0.30f },
                { "bright", "Brightness",   "Helligkeit",    0.55f },
                { "pull",   "Settle",       "Ordnen",        0.55f },
                { "tilt",   "Tilt",         "Neigung",       0.45f },
                { "colour", "Colour shift", "Farbversatz",   0.15f },
            }}
        };

        class SandScene : public Scene
        {
        public:
            const SceneInfo& info() const override   { return fhvis::info; }

            bool init (const Caps&, juce::String& error) override
            {
                const auto vs = fullscreenVertexShader();
                const std::string draw = shaders::get ("sand_draw");
                return pStep.build ("sand_step", vs, shaders::get ("sand_step"), error)
                    && pInit.build ("sand_init", vs, shaders::get ("sand_init"), error)
                    && pPlate.build ("sand_plate", vs, shaders::get ("sand_plate"), error)
                    && pDraw.build ("sand_draw", draw, draw, error);
            }

            void reset (uint32_t s) override
            {
                seed = s;
                needsInit = true;
                orbit = 0.0; stepCount = 0; modeMix = 1.0f; lastSlot = -1; lastPitchHue = lastPitchAmt = 0.0f;
                pickMode (0, modeA); pickMode (1, modeB);
            }

            void advanceClock (double seconds) override   { orbit += seconds * 0.05; }

            void render (const FrameContext& ctx, gl::Target& target) override
            {
                const auto& f = *ctx.features;
                const int q = (int) ctx.quality;
                const int tw = q == 3 ? 1024 : 512, th = q == 0 ? 256 : q == 1 ? 384 : 512;
                if (state.ensure (tw, th, GL_RGBA32F, false) || needsInit)
                {
                    for (auto* t : { &state.a, &state.b })
                    {
                        t->bind();
                        pInit.use();
                        ctx.apply (pInit);
                        gl::drawFullscreen();
                    }
                    needsInit = false;
                }

                // Modenwechsel alle 1–8 Takte (deterministisch), weich überblendet
                const int barsPer = juce::jlimit (1, 8, (int) std::lround (8.0f - ctx.p (1) * 7.0f));
                lastParam = ctx.p (0);
                lastPitchHue = f.pitchHue;
                lastPitchAmt = f.pitchAmt;
                const int slot = (int) std::floor (f.beatPosition / (4.0 * barsPer));
                if (slot != lastSlot)
                {
                    if (lastSlot >= 0) { modeA = currentMode(); pickMode (slot + 2, modeB); modeMix = 0.0f; }
                    lastSlot = slot;
                }
                const float dt = juce::jlimit (1.0f / 240.0f, 1.0f / 30.0f, ctx.dt) * ctx.speed;
                modeMix = std::min (1.0f, modeMix + dt / 0.6f);

                // die Platte schwingt mit Synth/Melodie, der Schlag (Kick/Snare) schüttelt sie
                const float shake = (2.0f + 7.0f * f.tonal * ctx.intensity + 1.5f * f.loudness + 14.0f * ctx.kick() * ctx.p (2)) * (0.4f + 0.6f * modeMix);
                pStep.use();
                ctx.apply (pStep);
                pStep.set ("uModeA", modeA[0], modeA[1], modeA[2], 0.0f);
                pStep.set ("uModeB", modeB[0], modeB[1], modeB[2], 0.0f);
                pStep.set ("uModeMix", modeMix * modeMix * (3.0f - 2.0f * modeMix));
                pStep.set ("uDt", dt);
                pStep.set ("uShake", shake * 0.05f);
                pStep.set ("uPull", 2.0f + 10.0f * ctx.p (5));
                for (int i = 0; i < 2; ++i)
                {
                    stepCount = (stepCount + 1) % 100000;
                    pStep.set ("uStep", (float) stepCount);
                    state.write().bind();
                    pStep.tex ("uState", 0, state.read().tex());
                    gl::drawFullscreen();
                    state.swap();
                }

                // Kamera: schräg von oben, langsamer Umlauf
                orbit = wrapPeriod (orbit + dt * (0.02 + 0.3 * ctx.p (3)), 6.283185307179586);
                const float tilt = 0.45f + 0.9f * ctx.p (6);
                const float dist = 2.35f - 0.1f * ctx.kick() * ctx.beatSync;
                const Vec3 eye { dist * std::cos (tilt) * (float) std::sin (orbit), dist * std::sin (tilt), dist * std::cos (tilt) * (float) std::cos (orbit) };
                const float aspect = (float) ctx.width / (float) std::max (1, ctx.height);
                const Mat4 proj = Mat4::perspective (0.75f, aspect, 0.05f, 30.0f);
                const Mat4 view = Mat4::lookAt (eye, { 0, 0, 0 }, { 0, 1, 0 });
                const Mat4 vp = proj * view;
                const auto inv = invert (vp);

                target.bind();
                pPlate.use();
                ctx.apply (pPlate);
                pPlate.setMat4 ("uInvViewProj", inv.m);
                pPlate.set ("uColShiftS", ctx.p (7));
                gl::drawFullscreen();

                glEnable (GL_BLEND);
                glBlendFunc (GL_ONE, GL_ONE);
                glEnable (GL_PROGRAM_POINT_SIZE);
                pDraw.use();
                ctx.apply (pDraw);
                pDraw.tex ("uState", 0, state.read().tex());
                pDraw.setMat4 ("uViewProj", vp.m);
                pDraw.set ("uWidth", tw);
                pDraw.set ("uPointScale", 3.4f * (float) ctx.height / 1080.0f);
                pDraw.set ("uBright", (0.12f + 0.5f * ctx.p (4)) * (262144.0f / (float) (tw * th)));
                pDraw.set ("uColShiftS", ctx.p (7));
                gl::drawFullscreen();
                glDrawArrays (GL_POINTS, 0, tw * th);
                glDisable (GL_PROGRAM_POINT_SIZE);
                glDisable (GL_BLEND);
            }

            void release() override
            {
                pStep.release(); pInit.release(); pPlate.release(); pDraw.release();
                state.release();
            }

            float resolutionScale (Quality) const override   { return 1.0f; }

        private:
            std::array<float, 3> currentMode() const
            {
                std::array<float, 3> r;
                for (int i = 0; i < 3; ++i) r[(size_t) i] = modeB[(size_t) i];   // nach dem Wechsel gilt B
                return r;
            }

            void pickMode (int slot, std::array<float, 3>& m) const
            {
                Rng r (seed * 7u + (uint32_t) slot * 2654435761u);
                const int lo = 1, hi = 3 + (int) std::lround (lastParam * 6.0f);
                int n = lo + (int) (r.uniform() * (float) (hi - lo + 1));
                int k = lo + (int) (r.uniform() * (float) (hi - lo + 1));
                if (lastPitchAmt > 0.2f)
                {
                    // Tonart/Akkord bestimmt die Figur: gleiche Harmonie → gleiche Mode, neue Harmonie → neue Figur
                    const int pc = ((int) std::lround (lastPitchHue * 12.0f)) % 12;
                    const int range = hi - lo + 1;
                    n = lo + pc % range;
                    k = lo + (pc * 5 + 3) % range;
                }
                if (k == n) k = n + 1 + (int) (r.uniform() * 2.0f);
                m = { (float) n, (float) k, r.uniform() > 0.5f ? 1.0f : -1.0f };
            }

            static Mat4 invert (const Mat4& a)
            {
                // allgemeine 4x4-Inverse (Kofaktoren)
                const float* m = a.m;
                float inv[16];
                inv[0] = m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
                inv[4] = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
                inv[8] = m[4]*m[9]*m[15] - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
                inv[12] = -m[4]*m[9]*m[14] + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];
                inv[1] = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
                inv[5] = m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
                inv[9] = -m[0]*m[9]*m[15] + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
                inv[13] = m[0]*m[9]*m[14] - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];
                inv[2] = m[1]*m[6]*m[15] - m[1]*m[7]*m[14] - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7] - m[13]*m[3]*m[6];
                inv[6] = -m[0]*m[6]*m[15] + m[0]*m[7]*m[14] + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7] + m[12]*m[3]*m[6];
                inv[10] = m[0]*m[5]*m[15] - m[0]*m[7]*m[13] - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7] - m[12]*m[3]*m[5];
                inv[14] = -m[0]*m[5]*m[14] + m[0]*m[6]*m[13] + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6] + m[12]*m[2]*m[5];
                inv[3] = -m[1]*m[6]*m[11] + m[1]*m[7]*m[10] + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7] + m[9]*m[3]*m[6];
                inv[7] = m[0]*m[6]*m[11] - m[0]*m[7]*m[10] - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7] - m[8]*m[3]*m[6];
                inv[11] = -m[0]*m[5]*m[11] + m[0]*m[7]*m[9] + m[4]*m[1]*m[11] - m[4]*m[3]*m[9] - m[8]*m[1]*m[7] + m[8]*m[3]*m[5];
                inv[15] = m[0]*m[5]*m[10] - m[0]*m[6]*m[9] - m[4]*m[1]*m[10] + m[4]*m[2]*m[9] + m[8]*m[1]*m[6] - m[8]*m[2]*m[5];
                float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
                det = std::abs (det) > 1e-12f ? 1.0f / det : 0.0f;
                Mat4 r;
                for (int i = 0; i < 16; ++i) r.m[i] = inv[i] * det;
                return r;
            }

            gl::Program pStep, pInit, pPlate, pDraw;
            gl::PingPong state;
            uint32_t seed = 1;
            bool needsInit = true;
            double orbit = 0.0;
            int stepCount = 0, lastSlot = -1;
            float modeMix = 1.0f, lastParam = 0.45f, lastPitchHue = 0.0f, lastPitchAmt = 0.0f;
            std::array<float, 3> modeA { 2, 3, 1 }, modeB { 3, 5, -1 };
        };
    }

    std::unique_ptr<Scene> makeSandScene()   { return std::make_unique<SandScene>(); }
}
