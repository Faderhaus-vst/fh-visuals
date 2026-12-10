// Szene "Swarm Script": GPU-Teilchenwolke (128k bis 1M Teilchen), die Formen und Text bildet.
// Compute-Shader (GL 4.3, Bild-Load/Store) mit Rückfallebene über Fragment-Shader (MRT, Ping-Pong) – gleiche Physik.
// Kick sprengt die Form auseinander, Federn ziehen sie wieder zusammen; Mitten treiben die Strömung.

#include "SceneCommon.h"
#include "../Shaders.h"

namespace fhvis
{
    namespace
    {
        const SceneInfo info {
            "particles", "Swarm Script", "Schwarmschrift", "GPU particle cloud forming shapes and text",
            {{
                { "shape",   "Shape",       "Form",          0.0f },
                { "morph",   "Auto morph",  "Auto-Wechsel",  0.9f },
                { "burst",   "Kick burst",  "Kick-Stoß",     0.6f },
                { "flow",    "Flow",        "Strömung",      0.4f },
                { "pull",    "Pull",        "Anziehung",     0.55f },
                { "trails",  "Trails",      "Spuren",        0.30f },
                { "orbit",   "Orbit",       "Umlauf",        0.35f },
                { "colour",  "Colour shift","Farbversatz",   0.15f },
            }}
        };

        constexpr int numShapes = 6;   // Text, Kugel, Knoten, Galaxie, Bild/Gitter, Welle

        class ParticleScene : public Scene
        {
        public:
            const SceneInfo& info() const override   { return fhvis::info; }

            bool init (const Caps& c, juce::String& error) override
            {
                useCompute = c.compute;
                const auto common = std::string (shaders::get ("particles_common"));
                const auto vs = fullscreenVertexShader();
                if (useCompute && ! pUpdateCs.buildCompute ("particles_update_cs", common + shaders::get ("particles_update_cs"), error))
                {
                    DBG ("compute failed, fallback: " << error);
                    useCompute = false;
                    error.clear();
                }
                const std::string draw = shaders::get ("particles_draw");
                return pUpdateFs.build ("particles_update_fs", vs, common + shaders::get ("particles_update_fs"), error)
                    && pInit.build ("particles_init", vs, shaders::get ("particles_init"), error)
                    && pDraw.build ("particles_draw", draw, draw, error)
                    && pCompose.build ("particles_compose", vs, shaders::get ("particles_compose"), error);
            }

            void reset (uint32_t s) override
            {
                seed = s;
                needsInit = true;
                currentShape = -1;
                camAngle = 0.0; simTime = 0.0; kickPush = 0.0f; zoom = 0.0f; swirlSm = 0.0f;
                lastTextVersion = 0;
            }

            void render (const FrameContext& ctx, gl::Target& target) override
            {
                const auto& f = *ctx.features;
                const int q = (int) ctx.quality;
                const int tw = q == 3 ? 1024 : 512, th = q == 0 ? 256 : q == 1 ? 512 : q == 2 ? 1024 : 1024;
                const bool fresh = state.ensure (tw, th, GL_RGBA32F, false, 2) | targets.ensure (tw, th, GL_RGBA32F, false);
                if (fresh || needsInit)
                {
                    if (history.fbo != 0) history.clear();
                    initState (ctx);
                    currentShape = -1;
                    needsInit = false;
                }
                const float dt = juce::jlimit (1.0f / 240.0f, 1.0f / 30.0f, ctx.dt) * ctx.speed;
                simTime += dt;

                // --- Form wählen: fest (Regler) oder automatisch alle 2–16 Takte
                int shape = juce::jlimit (0, numShapes - 1, (int) (ctx.p (0) * numShapes * 0.999f));
                if (ctx.p (1) > 0.02f)
                {
                    const int barsPer = juce::jlimit (1, 16, (int) std::lround (2.0f + (1.0f - ctx.p (1)) * 14.0f));
                    const int bar = (int) std::floor (f.beatPosition / 4.0);
                    shape = (shape + (bar / barsPer)) % numShapes;
                }
                const auto textVersion = ctx.media != nullptr ? ctx.media->textVersion() : 0u;
                if (shape != currentShape || (shape == 0 && textVersion != lastTextVersion))
                {
                    buildTargets (shape, ctx);
                    currentShape = shape;
                    lastTextVersion = textVersion;
                }

                // --- Kräfte
                kickPush = std::max (kickPush * std::exp (-dt / 0.12f), ctx.kick());
                swirlSm = smoothTo (swirlSm, f.tonal * ctx.intensity, dt, 0.3f);
                const float kickForce = kickPush * ctx.p (2) * 9.0f;
                const float turb = 0.1f + ctx.p (3) * 1.2f * (0.5f + f.mid * ctx.intensity);
                const float attract = 0.25f + ctx.p (4) * 0.9f;

                auto setPhysics = [&] (gl::Program& p)
                {
                    ctx.apply (p);
                    p.set ("uDt", dt);
                    p.set ("uAttract", attract);
                    p.set ("uTurb", turb);
                    p.set ("uKickForce", kickForce);
                    p.set ("uDamping", 3.6f);
                    p.set ("uSwirl", (ctx.p (6) - 0.3f) * 0.8f + 0.7f * swirlSm);   // Synth/Melodie lässt den Schwarm kreisen
                    p.set ("uSimTime", (float) wrapTo (simTime, loopPeriod));
                    setLoopTime (p, simTime);
                };

                if (useCompute)
                {
                    pUpdateCs.use();
                    setPhysics (pUpdateCs);
                    glBindImageTexture (0, state.read().colour[0].id, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA32F);
                    glBindImageTexture (1, state.read().colour[1].id, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA32F);
                    pUpdateCs.tex ("uTargets", 2, targets.tex());
                    glUniform2i (pUpdateCs.loc ("uSize"), tw, th);
                    glDispatchCompute ((GLuint) ((tw + 15) / 16), (GLuint) ((th + 15) / 16), 1);
                    glMemoryBarrier (GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
                }
                else
                {
                    state.write().bind();
                    pUpdateFs.use();
                    setPhysics (pUpdateFs);
                    pUpdateFs.tex ("uPos", 0, state.read().tex (0));
                    pUpdateFs.tex ("uVel", 1, state.read().tex (1));
                    pUpdateFs.tex ("uTargets", 2, targets.tex());
                    gl::drawFullscreen();
                    state.swap();
                }

                // --- Kamera
                camAngle = wrapTo (camAngle + dt * (0.08f + ctx.p (6) * 0.5f) * (1.0f + 0.5f * f.bass * ctx.intensity), 6.283185307179586);
                zoom = smoothTo (zoom, kickPush * 0.25f * ctx.beatSync, dt, 0.08f);
                const float dist = 4.4f - zoom;
                // Schwenk statt Umlauf (Schrift bleibt lesbar), Galaxie/Kugel dürfen weiter drehen
                const bool readable = currentShape == 0 || currentShape == 4;
                const float yaw = readable ? 0.75f * (float) std::sin (camAngle) : (float) camAngle;
                const Vec3 eye { std::sin (yaw) * dist, 0.5f * (float) std::sin (camAngle * 2.0) + (currentShape == 3 ? 1.4f : 0.0f), std::cos (yaw) * dist };
                const float aspect = (float) ctx.width / (float) std::max (1, ctx.height);
                const Mat4 vp = Mat4::perspective (0.75f, aspect, 0.05f, 50.0f) * Mat4::lookAt (eye, { 0, 0, 0 }, { 0, 1, 0 });

                // --- Zeichnen (additiv in HDR), dann Spuren mischen
                fresh2.ensure (ctx.width, ctx.height, GL_RGBA16F, true);
                fresh2.clear();
                fresh2.bind();
                glEnable (GL_BLEND);
                glBlendFunc (GL_ONE, GL_ONE);
                glEnable (GL_PROGRAM_POINT_SIZE);
                pDraw.use();
                ctx.apply (pDraw);
                pDraw.tex ("uPos", 0, state.read().tex (0));
                pDraw.tex ("uVel", 1, state.read().tex (1));
                pDraw.tex ("uTargets", 2, targets.tex());
                pDraw.setMat4 ("uViewProj", vp.m);
                pDraw.set ("uWidth", tw);
                pDraw.set ("uPointScale", 2.6f * (float) ctx.height / 1080.0f * 4.2f);
                const float countNorm = 524288.0f / (float) (tw * th);
                pDraw.set ("uBright", 0.45f * countNorm * (0.7f + 0.6f * f.loudness));
                pDraw.set ("uColShift", ctx.p (7));
                gl::drawFullscreen();   // VAO binden (leer)
                glDrawArrays (GL_POINTS, 0, tw * th);
                glDisable (GL_PROGRAM_POINT_SIZE);
                glDisable (GL_BLEND);

                history.ensure (ctx.width, ctx.height, GL_RGBA16F, true);
                target.bind();
                pCompose.use();
                ctx.apply (pCompose);
                pCompose.tex ("uAccum", 0, fresh2.tex());
                pCompose.tex ("uPrev", 1, history.tex());
                pCompose.set ("uTrail", ctx.p (5) * 0.9f);
                pCompose.set ("uColShift", ctx.p (7));
                gl::drawFullscreen();
                glBindFramebuffer (GL_READ_FRAMEBUFFER, target.fbo);
                glBindFramebuffer (GL_DRAW_FRAMEBUFFER, history.fbo);
                glBlitFramebuffer (0, 0, target.w, target.h, 0, 0, history.w, history.h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
                target.bind();
            }

            void advanceClock (double s) override   { simTime += s; camAngle = wrapTo (camAngle + s * 0.2, 6.283185307179586); }

            void release() override
            {
                for (auto* p : { &pUpdateCs, &pUpdateFs, &pInit, &pDraw, &pCompose })
                    p->release();
                state.release(); targets.release(); fresh2.release(); history.release();
            }

            float resolutionScale (Quality q) const override   { return q == Quality::ultra ? 1.0f : q == Quality::low ? 0.75f : 1.0f; }

        private:
            void initState (const FrameContext& ctx)
            {
                for (auto* t : { &state.a, &state.b })
                {
                    t->bind();
                    pInit.use();
                    ctx.apply (pInit);
                    gl::drawFullscreen();
                }
            }

            /** Zielpunkte auf der CPU erzeugen (xyz + Farbton w) und hochladen. */
            void buildTargets (int shape, const FrameContext& ctx)
            {
                const int w = targets.w, h = targets.h, n = w * h;
                std::vector<float> data ((size_t) n * 4);
                Rng r (seed * 977u + (uint32_t) shape * 7919u);
                auto put = [&] (int i, float x, float y, float z, float tone)
                {
                    data[(size_t) i * 4] = x; data[(size_t) i * 4 + 1] = y; data[(size_t) i * 4 + 2] = z; data[(size_t) i * 4 + 3] = tone;
                };

                if (shape == 0 || shape == 4)
                {
                    // Text (oder Bild): Maske rastern, helle Pixel als Ziele
                    std::vector<std::pair<float, float>> pts;
                    float imgAspect = 4.0f;
                    if (shape == 4 && ctx.media != nullptr && ctx.media->imageCopy().isValid())
                    {
                        auto img = ctx.media->imageCopy();
                        const int mw = 640, mh = std::max (16, (int) (640.0f * img.getHeight() / std::max (1, img.getWidth())));
                        auto small = img.rescaled (mw, mh, juce::Graphics::mediumResamplingQuality);
                        imgAspect = (float) mw / (float) mh;
                        for (int y = 0; y < mh; ++y)
                            for (int x = 0; x < mw; ++x)
                            {
                                const auto c = small.getPixelAt (x, y);
                                if (c.getAlpha() > 100 && c.getPerceivedBrightness() > 0.35f)
                                    pts.push_back ({ (float) x / mw, (float) y / mh });
                            }
                    }
                    if (pts.size() < 64)
                    {
                        juce::String text = ctx.media != nullptr ? ctx.media->text() : juce::String ("FADERHAUS");
                        if (shape == 4) text = "*";
                        if (text.trim().isEmpty()) text = "FADERHAUS";
                        const int mw = 2048, mh = 512;
                        juce::Image mask (juce::Image::SingleChannel, mw, mh, true);
                        {
                            juce::Graphics g (mask);
                            g.setColour (juce::Colours::white);
                            juce::Font font (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), 330.0f, juce::Font::bold));
                            const float tw = juce::GlyphArrangement::getStringWidth (font, text);
                            if (tw > mw * 0.94f)
                                font = font.withHeight (330.0f * mw * 0.94f / tw);
                            g.setFont (font);
                            g.drawText (text, 0, 0, mw, mh, juce::Justification::centred);
                        }
                        int minX = mw, maxX = 0, minY = mh, maxY = 0;
                        for (int y = 0; y < mh; y += 2)
                            for (int x = 0; x < mw; x += 2)
                                if (mask.getPixelAt (x, y).getAlpha() > 128)
                                {
                                    pts.push_back ({ (float) x, (float) y });
                                    minX = std::min (minX, x); maxX = std::max (maxX, x); minY = std::min (minY, y); maxY = std::max (maxY, y);
                                }
                        const float bw = (float) std::max (1, maxX - minX), bh = (float) std::max (1, maxY - minY);
                        imgAspect = bw / bh;
                        for (auto& p : pts) { p.first = (p.first - (float) minX) / bw; p.second = (p.second - (float) minY) / bh; }
                    }
                    if (pts.empty()) pts.push_back ({ 0.5f, 0.5f });
                    const float sx = imgAspect >= 1.0f ? std::min (4.4f, 2.4f * imgAspect) : 2.4f * imgAspect, sy = sx / imgAspect;
                    for (int i = 0; i < n; ++i)
                    {
                        const auto& p = pts[(size_t) (r.next() % (uint32_t) pts.size())];
                        const float jx = r.range (-0.002f, 0.002f) * sx, jy = r.range (-0.004f, 0.004f) * sy;
                        put (i, (p.first - 0.5f) * sx + jx, (0.5f - p.second) * sy + jy, r.range (-0.06f, 0.06f), p.first * 0.8f + r.range (0.0f, 0.15f));
                    }
                }
                else if (shape == 1)
                {
                    // Kugelschale mit Längenstreifen
                    for (int i = 0; i < n; ++i)
                    {
                        const float u = r.uniform(), v = r.uniform();
                        const float th2 = 6.2831853f * u, ph = std::acos (2.0f * v - 1.0f);
                        float rad = 1.35f + 0.04f * std::sin (ph * 24.0f) + r.range (-0.02f, 0.02f);
                        if (i % 5 == 0) rad = 0.55f * std::cbrt (r.uniform());   // Kern
                        put (i, rad * std::sin (ph) * std::cos (th2), rad * std::cos (ph), rad * std::sin (ph) * std::sin (th2), (float) (ph / 3.14159f));
                    }
                }
                else if (shape == 2)
                {
                    // Torusknoten (3,5) mit Rohr
                    for (int i = 0; i < n; ++i)
                    {
                        const float t = r.uniform() * 6.2831853f;
                        const float rr = 1.0f + 0.4f * std::cos (5.0f * t);
                        const Vec3 c { rr * std::cos (3.0f * t), rr * std::sin (3.0f * t), 0.4f * std::sin (5.0f * t) };
                        const float a = r.uniform() * 6.2831853f, tube = 0.12f * std::sqrt (r.uniform());
                        put (i, c.x + tube * std::cos (a), c.y + tube * std::sin (a), c.z + tube * std::cos (a + 1.3f), t / 6.2831853f);
                    }
                }
                else if (shape == 3)
                {
                    // Galaxie: Spiralarme
                    for (int i = 0; i < n; ++i)
                    {
                        const float arm = (float) (r.next() % 3u);
                        const float rad = std::pow (r.uniform(), 0.7f) * 2.2f;
                        const float ang = arm * 2.094f + rad * 2.4f + r.range (-0.35f, 0.35f) / (0.3f + rad);
                        const float y = r.range (-1.0f, 1.0f) * 0.08f * (1.0f - rad / 2.4f) + (i % 7 == 0 ? r.range (-0.25f, 0.25f) * std::exp (-rad * 2.0f) : 0.0f);
                        put (i, rad * std::cos (ang), y, rad * std::sin (ang), 1.0f - rad / 2.2f);
                    }
                }
                else
                {
                    // Welle: Fläche aus Linien (Spektrum-Landschaft wird im Fluss lebendig)
                    for (int i = 0; i < n; ++i)
                    {
                        const float x = r.range (-2.4f, 2.4f);
                        const float line = std::floor (r.uniform() * 48.0f);
                        const float z = -1.6f + line / 48.0f * 3.2f;
                        const float y = 0.35f * std::sin (x * 2.1f + line * 0.31f) * std::cos (z * 1.7f) + r.range (-0.006f, 0.006f);
                        put (i, x, y - 0.2f, z, (x + 2.4f) / 4.8f);
                    }
                }
                targets.colour[0].upload (data.data(), GL_RGBA, GL_FLOAT);
            }

            gl::Program pUpdateCs, pUpdateFs, pInit, pDraw, pCompose;
            gl::PingPong state;
            gl::Target targets, fresh2, history;
            bool useCompute = false, needsInit = true;
            uint32_t seed = 1, lastTextVersion = 0;
            int currentShape = -1;
            double camAngle = 0.0, simTime = 0.0;
            float kickPush = 0.0f, zoom = 0.0f, swirlSm = 0.0f;
        };
    }

    std::unique_ptr<Scene> makeParticleScene()   { return std::make_unique<ParticleScene>(); }
}
