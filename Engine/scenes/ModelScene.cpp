// Szene "Chrome Idol": 3D-Modell (OBJ/STL/PLY/GLB/GLTF oder eingebauter Knoten) in einem prozeduralen Studio.
// Materialien Chrom, Gold, Holo (Dünnschicht-Schillern) und Staub (Punktwolke auf der Oberfläche).
// Kick: Puls + Stacheln aus dem Rauschen, Bass dreht, Spektrum verformt die Oberfläche bandweise.

#include "SceneCommon.h"
#include "../Shaders.h"

namespace fhvis
{
    namespace
    {
        const SceneInfo info {
            "model", "Chrome Idol", "Chromfigur", "3D model in a procedural studio: chrome, gold, holo, dust",
            {{
                { "material", "Material",     "Material",      0.0f },
                { "spin",     "Spin",         "Drehung",       0.45f },
                { "pulse",    "Kick pulse",   "Kick-Puls",     0.55f },
                { "warp",     "Warp",         "Verformung",    0.35f },
                { "rough",    "Roughness",    "Rauheit",       0.15f },
                { "lights",   "Lights",       "Lichter",       0.60f },
                { "scatter",  "Dust scatter", "Staub-Streuung",0.30f },
                { "colour",   "Colour shift", "Farbversatz",   0.10f },
            }}
        };

        class ModelScene : public Scene
        {
        public:
            const SceneInfo& info() const override   { return fhvis::info; }

            bool init (const Caps&, juce::String& error) override
            {
                const std::string env = shaders::get ("model_env");
                const std::string mesh = env + shaders::get ("model_mesh");
                const std::string dust = env + shaders::get ("model_dust");
                return pBg.build ("model_bg", fullscreenVertexShader(), env + shaders::get ("model_bg"), error)
                    && pMesh.build ("model_mesh", mesh, mesh, error)
                    && pDust.build ("model_dust", dust, dust, error);
            }

            void reset (uint32_t s) override
            {
                seed = s;
                angle = 0.0; tilt = 0.0f; pulse = 0.0f; simT = 0.0; envRot = 0.0;
            }

            void render (const FrameContext& ctx, gl::Target& target) override
            {
                const auto& f = *ctx.features;
                const float dt = juce::jlimit (1.0f / 240.0f, 1.0f / 20.0f, ctx.dt) * ctx.speed;
                simT += dt * (0.6f + f.mid * ctx.intensity);
                angle = wrapTo (angle + dt * (0.15f + ctx.p (1) * 1.2f * (0.6f + 0.8f * f.bass * ctx.intensity)), 6.283185307179586);
                tilt = smoothTo (tilt, 0.25f * (float) std::sin (simT * 0.21), dt, 0.5f);
                pulse = std::max (pulse * std::exp (-dt / 0.16f), ctx.kick());
                envRot = wrapTo (envRot + dt * 0.05f, 6.283185307179586);

                ensureMesh (ctx);
                ensureMsaa (ctx.width, ctx.height, ctx.quality);

                // Kamera
                const float aspect = (float) ctx.width / (float) std::max (1, ctx.height);
                const float fov = 0.7f;
                const Vec3 eye { 0.35f * (float) std::sin (simT * 0.13), 0.25f, 3.3f - 0.25f * pulse * ctx.beatSync };
                const Mat4 view = Mat4::lookAt (eye, { 0, 0, 0 }, { 0, 1, 0 });
                const Mat4 vp = Mat4::perspective (fov, aspect, 0.05f, 50.0f) * view;
                const float scale = 1.0f + 0.10f * pulse * ctx.p (2);
                const Mat4 model = Mat4::rotateY ((float) angle) * Mat4::rotateX (tilt + 0.3f) * Mat4::scale (scale);
                // Kamera-Rotation für den Hintergrund (Inverse der Ansicht, 3x3)
                const float camRot[9] = { view.m[0], view.m[4], view.m[8], view.m[1], view.m[5], view.m[9], view.m[2], view.m[6], view.m[10] };

                glBindFramebuffer (GL_FRAMEBUFFER, msFbo);
                glViewport (0, 0, msW, msH);
                glClearColor (0, 0, 0, 1);
                glClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

                const float lightBoost = (0.4f + 1.2f * ctx.p (5)) * (1.0f + 0.8f * pulse);
                auto setEnv = [&] (gl::Program& p)
                {
                    ctx.apply (p);
                    p.set ("uRes", (float) msW, (float) msH);
                    p.set ("uLightBoost", lightBoost);
                    p.set ("uEnvRot", (float) envRot);
                    setLoopTime (p, simT);
                    p.set ("uFilmPhase", (float) wrapTo (simT * 0.25, 1.0));
                    p.set ("uTwinkle", (float) wrapTo (simT * 3.0, 6.283185307179586));
                    p.set ("uColShift2", ctx.p (7));
                };

                pBg.use();
                setEnv (pBg);
                pBg.setMat3 ("uCamRot", camRot);
                pBg.set ("uTanFov", std::tan (fov * 0.5f));
                pBg.set ("uBgLevel", 0.5f);
                pBg.set ("uLightBoost", 0.06f * lightBoost);   // Lichtfelder nur angedeutet
                gl::drawFullscreen();

                const int material = juce::jlimit (0, 3, (int) (ctx.p (0) * 3.999f));
                if (material < 3 && indexCount > 0)
                {
                    glEnable (GL_DEPTH_TEST);
                    glDepthFunc (GL_LESS);
                    pMesh.use();
                    setEnv (pMesh);
                    pMesh.setMat4 ("uModel", model.m);
                    pMesh.setMat4 ("uViewProj", vp.m);
                    pMesh.set ("uEye", eye.x, eye.y, eye.z);
                    pMesh.set ("uDisplace", ctx.p (3) * 0.12f * (0.5f + f.mid * ctx.intensity));
                    pMesh.set ("uSpike", pulse * ctx.p (2) * 0.25f);
                    pMesh.set ("uMaterial", material);
                    pMesh.set ("uRough", ctx.p (4));
                    pMesh.set ("uRim", 0.3f + 1.5f * f.onset * ctx.intensity);
                    glBindVertexArray (meshVao);
                    glDrawElements (GL_TRIANGLES, indexCount, GL_UNSIGNED_INT, nullptr);
                    glBindVertexArray (0);
                    glDisable (GL_DEPTH_TEST);
                }
                else if (dustCount > 0)
                {
                    glEnable (GL_BLEND);
                    glBlendFunc (GL_ONE, GL_ONE);
                    glEnable (GL_PROGRAM_POINT_SIZE);
                    pDust.use();
                    setEnv (pDust);
                    pDust.setMat4 ("uModel", model.m);
                    pDust.setMat4 ("uViewProj", vp.m);
                    pDust.set ("uScatter", ctx.p (6) * 0.15f + pulse * ctx.p (2) * 0.35f);
                    pDust.set ("uPointScale", 2.4f * (float) msH / 1080.0f * 3.3f);
                    pDust.set ("uBright", 0.9f * (250000.0f / (float) dustCount) * (0.7f + 0.6f * f.loudness));
                    glBindVertexArray (dustVao);
                    glDrawArrays (GL_POINTS, 0, dustCount);
                    glBindVertexArray (0);
                    glDisable (GL_PROGRAM_POINT_SIZE);
                    glDisable (GL_BLEND);
                }

                // MSAA auflösen ins HDR-Ziel
                glBindFramebuffer (GL_READ_FRAMEBUFFER, msFbo);
                glBindFramebuffer (GL_DRAW_FRAMEBUFFER, target.fbo);
                glBlitFramebuffer (0, 0, msW, msH, 0, 0, target.w, target.h, GL_COLOR_BUFFER_BIT, msW == target.w ? GL_NEAREST : GL_LINEAR);
                target.bind();
            }

            void advanceClock (double s) override   { simT += s * 0.8; }

            void release() override
            {
                pBg.release(); pMesh.release(); pDust.release();
                deleteMesh();
                if (msFbo != 0) glDeleteFramebuffers (1, &msFbo);
                if (msColour != 0) glDeleteRenderbuffers (1, &msColour);
                if (msDepth != 0) glDeleteRenderbuffers (1, &msDepth);
                msFbo = msColour = msDepth = 0;
                msW = msH = 0;
            }

            float resolutionScale (Quality) const override   { return 1.0f; }

        private:
            void ensureMsaa (int w, int h, Quality q)
            {
                const int samples = q == Quality::low ? 2 : q == Quality::ultra ? 8 : 4;
                if (msFbo != 0 && msW == w && msH == h && msSamples == samples)
                    return;
                if (msFbo != 0) glDeleteFramebuffers (1, &msFbo);
                if (msColour != 0) glDeleteRenderbuffers (1, &msColour);
                if (msDepth != 0) glDeleteRenderbuffers (1, &msDepth);
                GLint maxS = 4;
                glGetIntegerv (GL_MAX_SAMPLES, &maxS);
                const int s = std::min (samples, (int) maxS);
                glGenRenderbuffers (1, &msColour);
                glBindRenderbuffer (GL_RENDERBUFFER, msColour);
                glRenderbufferStorageMultisample (GL_RENDERBUFFER, s, GL_RGBA16F, w, h);
                glGenRenderbuffers (1, &msDepth);
                glBindRenderbuffer (GL_RENDERBUFFER, msDepth);
                glRenderbufferStorageMultisample (GL_RENDERBUFFER, s, GL_DEPTH_COMPONENT24, w, h);
                glGenFramebuffers (1, &msFbo);
                glBindFramebuffer (GL_FRAMEBUFFER, msFbo);
                glFramebufferRenderbuffer (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msColour);
                glFramebufferRenderbuffer (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, msDepth);
                msW = w; msH = h; msSamples = samples;
            }

            void deleteMesh()
            {
                for (GLuint* b : { &meshVbo, &meshIbo, &dustVbo })
                    if (*b != 0) { glDeleteBuffers (1, b); *b = 0; }
                for (GLuint* a : { &meshVao, &dustVao })
                    if (*a != 0) { glDeleteVertexArrays (1, a); *a = 0; }
                indexCount = dustCount = 0;
            }

            void ensureMesh (const FrameContext& ctx)
            {
                std::shared_ptr<const Mesh> m = ctx.media != nullptr ? ctx.media->mesh() : nullptr;
                const uint32_t version = ctx.media != nullptr ? ctx.media->meshVersion() : 0u;
                if (meshVao != 0 && version == loadedVersion)
                    return;
                loadedVersion = version;
                if (m == nullptr)
                {
                    if (builtIn == nullptr)
                        builtIn = models::builtIn (0);
                    m = builtIn;
                }
                deleteMesh();

                // verschachtelt: Position, Normale
                std::vector<float> inter (m->numVertices() * 6);
                for (size_t i = 0; i < m->numVertices(); ++i)
                    for (int k = 0; k < 3; ++k)
                    {
                        inter[i * 6 + (size_t) k] = m->positions[i * 3 + (size_t) k];
                        inter[i * 6 + 3 + (size_t) k] = m->normals[i * 3 + (size_t) k];
                    }
                glGenVertexArrays (1, &meshVao);
                glBindVertexArray (meshVao);
                glGenBuffers (1, &meshVbo);
                glBindBuffer (GL_ARRAY_BUFFER, meshVbo);
                glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (inter.size() * sizeof (float)), inter.data(), GL_STATIC_DRAW);
                glEnableVertexAttribArray (0);
                glVertexAttribPointer (0, 3, GL_FLOAT, GL_FALSE, 24, nullptr);
                glEnableVertexAttribArray (1);
                glVertexAttribPointer (1, 3, GL_FLOAT, GL_FALSE, 24, (const void*) 12);
                glGenBuffers (1, &meshIbo);
                glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, meshIbo);
                glBufferData (GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr) (m->indices.size() * sizeof (uint32_t)), m->indices.data(), GL_STATIC_DRAW);
                indexCount = (GLsizei) m->indices.size();
                glBindVertexArray (0);

                // Staub: Punkte flächengewichtet auf der Oberfläche verteilen
                const size_t tris = m->numTriangles();
                std::vector<float> cdf (tris);
                double total = 0.0;
                for (size_t t = 0; t < tris; ++t)
                {
                    const float* a = &m->positions[m->indices[t * 3] * 3];
                    const float* b = &m->positions[m->indices[t * 3 + 1] * 3];
                    const float* c = &m->positions[m->indices[t * 3 + 2] * 3];
                    const Vec3 e1 { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, e2 { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
                    const Vec3 cr = cross (e1, e2);
                    total += 0.5 * std::sqrt (dot (cr, cr));
                    cdf[t] = (float) total;
                }
                const int points = 300000;
                std::vector<float> dust ((size_t) points * 6);
                Rng r (seed + 4242u);
                for (int i = 0; i < points && total > 0.0; ++i)
                {
                    const float x = r.uniform() * (float) total;
                    const size_t t = (size_t) (std::lower_bound (cdf.begin(), cdf.end(), x) - cdf.begin());
                    const size_t tt = std::min (t, tris - 1);
                    float u = r.uniform(), v = r.uniform();
                    if (u + v > 1.0f) { u = 1.0f - u; v = 1.0f - v; }
                    const float w0 = 1.0f - u - v;
                    for (int k = 0; k < 3; ++k)
                    {
                        const uint32_t ia = m->indices[tt * 3], ib = m->indices[tt * 3 + 1], ic = m->indices[tt * 3 + 2];
                        dust[(size_t) i * 6 + (size_t) k] = w0 * m->positions[ia * 3 + (size_t) k] + u * m->positions[ib * 3 + (size_t) k] + v * m->positions[ic * 3 + (size_t) k];
                        dust[(size_t) i * 6 + 3 + (size_t) k] = w0 * m->normals[ia * 3 + (size_t) k] + u * m->normals[ib * 3 + (size_t) k] + v * m->normals[ic * 3 + (size_t) k];
                    }
                }
                glGenVertexArrays (1, &dustVao);
                glBindVertexArray (dustVao);
                glGenBuffers (1, &dustVbo);
                glBindBuffer (GL_ARRAY_BUFFER, dustVbo);
                glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (dust.size() * sizeof (float)), dust.data(), GL_STATIC_DRAW);
                glEnableVertexAttribArray (0);
                glVertexAttribPointer (0, 3, GL_FLOAT, GL_FALSE, 24, nullptr);
                glEnableVertexAttribArray (1);
                glVertexAttribPointer (1, 3, GL_FLOAT, GL_FALSE, 24, (const void*) 12);
                glBindVertexArray (0);
                dustCount = points;
            }

            gl::Program pBg, pMesh, pDust;
            GLuint meshVao = 0, meshVbo = 0, meshIbo = 0, dustVao = 0, dustVbo = 0;
            GLsizei indexCount = 0, dustCount = 0;
            GLuint msFbo = 0, msColour = 0, msDepth = 0;
            int msW = 0, msH = 0, msSamples = 0;
            uint32_t loadedVersion = 0, seed = 1;
            std::shared_ptr<Mesh> builtIn;
            double angle = 0.0, simT = 0.0, envRot = 0.0;
            float tilt = 0.0f, pulse = 0.0f;
        };
    }

    std::unique_ptr<Scene> makeModelScene()   { return std::make_unique<ModelScene>(); }
}
