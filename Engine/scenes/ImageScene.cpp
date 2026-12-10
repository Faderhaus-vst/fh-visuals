// Szene "Melt": Foto, Logo oder Video wird von der Musik verformt – Zoom-Fall (Bild-Tunnel), Verschmieren,
// Kaleidoskop, Spektrum-Wellen, Farbsäume, Duoton aus der Palette. Rückkopplung über einen Ping-Pong-Puffer.
// Ohne geladenes Medium zeigt die Szene ein eingebautes Motiv.

#include "SceneCommon.h"
#include "../Shaders.h"

namespace fhvis
{
    namespace
    {
        const SceneInfo info {
            "image", "Melt", "Schmelze", "Photo/logo/video deformed by the music",
            {{
                { "zoom",    "Zoom fall",    "Zoom-Fall",     0.45f },
                { "smear",   "Smear",        "Verschmieren",  0.40f },
                { "kaleido", "Kaleidoscope", "Kaleidoskop",   0.00f },
                { "spin",    "Spin",         "Drehung",       0.40f },
                { "ripple",  "Ripple",       "Wellen",        0.40f },
                { "split",   "RGB split",    "Farbsäume",     0.30f },
                { "duo",     "Duotone",      "Duoton",        0.25f },
                { "stamp",   "Kick stamp",   "Kick-Stempel",  0.60f },
            }}
        };

        class ImageScene : public Scene
        {
        public:
            const SceneInfo& info() const override   { return fhvis::info; }

            bool init (const Caps&, juce::String& error) override
            {
                const auto vs = fullscreenVertexShader();
                return pDemo.build ("image_demo", vs, shaders::get ("image_demo"), error)
                    && pFeed.build ("image_feedback", vs, shaders::get ("image_feedback"), error)
                    && pShow.build ("image_display", vs, shaders::get ("image_display"), error);
            }

            void reset (uint32_t) override
            {
                needsClear = true;
                flowT = 0.0; ripplePhase = 0.0; spin = 0.0f; stampEnv = 0.0f; kaleidoRot = 0.0;
                lastKick = -1;
            }

            void render (const FrameContext& ctx, gl::Target& target) override
            {
                const auto& f = *ctx.features;
                const float dt = juce::jlimit (1.0f / 240.0f, 1.0f / 20.0f, ctx.dt) * ctx.speed;
                const bool fresh = feed.ensure (ctx.width, ctx.height, GL_RGBA16F, true);

                // Quelle: Medium oder eingebautes Motiv (einmal gerendert)
                GLuint src = 0;
                float srcAspect = 16.0f / 9.0f;
                if (ctx.media != nullptr && ctx.media->hasImage())
                {
                    src = ctx.media->imageTexture();
                    srcAspect = (float) ctx.media->imageWidth() / (float) std::max (1, ctx.media->imageHeight());
                }
                else
                {
                    if (demo.ensure (1920, 1080, GL_RGBA16F, true) || ! demoDone)
                    {
                        demo.bind();
                        pDemo.use();
                        ctx.apply (pDemo);
                        pDemo.set ("uRes", 1920.0f, 1080.0f);
                        gl::drawFullscreen();
                        demo.colour[0].setFilter (true, true);
                        demoDone = true;
                    }
                    src = demo.tex();
                }

                if (fresh || needsClear)
                {
                    feed.clear();
                    needsClear = false;
                    stampEnv = 1.0f;
                }

                // Hüllkurven
                if (f.kickCount != lastKick)
                {
                    if (lastKick >= 0)
                        stampEnv = 1.0f;
                    lastKick = f.kickCount;
                }
                stampEnv *= std::exp (-dt / 0.09f);
                const double flowStep = dt * (0.6f + 1.5f * f.mid * ctx.intensity);
                flowT += flowStep;
                ripplePhase = wrapTo (ripplePhase + flowStep * 6.0, 6.283185307179586);
                spin = smoothTo (spin, (ctx.p (3) - 0.5f) * 1.2f + (ctx.p (3) - 0.5f) * 2.0f * f.bass * ctx.intensity, dt, 0.3f);
                kaleidoRot = wrapTo (kaleidoRot + dt * (ctx.p (3) - 0.5f) * 0.6f, 6.283185307179586);

                const float outAspect = (float) ctx.width / (float) std::max (1, ctx.height);
                // "Cover": Bild füllt das Bild, Überstand wird abgeschnitten
                const float sx = srcAspect > outAspect ? outAspect / srcAspect : 1.0f;
                const float sy = srcAspect > outAspect ? 1.0f : srcAspect / outAspect;

                const float zoom = ctx.p (0) * (0.5f + 1.8f * f.kickEnv * ctx.intensity);
                // Stempel: ständig ein wenig (Bild bleibt sichtbar), auf dem Kick voll; Rahmengröße folgt dem Zoom
                const float stamp = juce::jlimit (0.0f, 1.0f, 0.08f + (1.0f - ctx.p (0)) * 0.25f + stampEnv * ctx.p (7) * ctx.intensity);
                const float stampScale = ctx.p (0) > 0.05f ? juce::jlimit (0.3f, 1.0f, 1.0f - ctx.p (0) * 0.9f - 0.15f * stampEnv) : 1.0f;

                feed.write().bind();
                pFeed.use();
                ctx.apply (pFeed);
                pFeed.tex ("uPrev", 0, feed.read().tex());
                pFeed.tex ("uSource", 1, src);
                pFeed.set ("uSrcScale", sx, sy);
                pFeed.set ("uZoom", zoom);
                pFeed.set ("uSpin", spin);
                pFeed.set ("uSmear", ctx.p (1) * (0.4f + 1.6f * f.bass * ctx.intensity));
                pFeed.set ("uRipple", ctx.p (4) * 2.0f * ctx.intensity);
                pFeed.set ("uStamp", stamp);
                pFeed.set ("uStampScale", stampScale);
                pFeed.set ("uDecay", 0.985f);
                pFeed.set ("uDt", dt);
                pFeed.set ("uFlowT", (float) wrapTo (flowT, loopPeriod));
                pFeed.set ("uRipplePhase", (float) ripplePhase);
                setLoopTime (pFeed, flowT);
                gl::drawFullscreen();
                feed.swap();

                target.bind();
                pShow.use();
                ctx.apply (pShow);
                pShow.tex ("uFeed", 0, feed.read().tex());
                const float k = ctx.p (2);
                pShow.set ("uSegments", k < 0.05f ? 1.0f : std::round (2.0f + k * 10.0f));
                pShow.set ("uKaleidoRot", (float) kaleidoRot);
                pShow.set ("uSplit", ctx.p (5) * (0.3f + 1.5f * ctx.kick()));
                pShow.set ("uDuo", ctx.p (6));
                pShow.set ("uGain", 1.0f + 0.8f * stampEnv * ctx.intensity);
                pShow.set ("uColShift", 0.0f);
                gl::drawFullscreen();
            }

            void advanceClock (double s) override   { flowT += s * 0.8; }

            void release() override
            {
                for (auto* p : { &pDemo, &pFeed, &pShow })
                    p->release();
                feed.release(); demo.release();
                demoDone = false;
            }

            float resolutionScale (Quality) const override   { return 1.0f; }

        private:
            gl::Program pDemo, pFeed, pShow;
            gl::PingPong feed;
            gl::Target demo;
            bool needsClear = true, demoDone = false;
            double flowT = 0.0, ripplePhase = 0.0, kaleidoRot = 0.0;
            float spin = 0.0f, stampEnv = 0.0f;
            int lastKick = -1;
        };
    }

    std::unique_ptr<Scene> makeImageScene()   { return std::make_unique<ImageScene>(); }
}
