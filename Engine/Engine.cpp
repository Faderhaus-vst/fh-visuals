#include "Engine.h"
#include "Palettes.h"
#include <cmath>

using namespace juce::gl;

namespace fhvis
{
    namespace
    {
        const char* fullscreenVs = R"GLSL(
out vec2 vUv;
void main()
{
    vec2 p = vec2 ((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vUv = p;
    gl_Position = vec4 (p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

        // Szenenwechsel: Auflösen entlang Rauschen + Helligkeit, mit leichtem Zoom
        const char* blendFs = R"GLSL(
in vec2 vUv; out vec4 o;
uniform sampler2D uA, uB;
uniform float uT;
void main()
{
    float t = uT;
    vec2 c = vUv - 0.5;
    vec3 a = texture (uA, 0.5 + c * (1.0 - 0.06 * t)).rgb;
    vec3 b = texture (uB, 0.5 + c * (1.0 + 0.06 * (1.0 - t))).rgb;
    float n = fbm (vec3 (vUv * vec2 (uRes.x / uRes.y, 1.0) * 3.0, 1.7)) * 0.75 + clamp (luma (b), 0.0, 1.0) * 0.25;
    float m = smoothstep (n - 0.12, n + 0.12, t * 1.3 - 0.15);
    vec3 edge = pal (n + 0.3) * 2.0 * (1.0 - abs (m * 2.0 - 1.0)) * (1.0 - t) * t * 4.0;
    o = vec4 (mix (a, b, m) + edge * 0.25, 1.0);
}
)GLSL";

        const char* prefilterFs = R"GLSL(
in vec2 vUv; out vec4 o;
uniform sampler2D uSrc;
uniform vec2 uTexel;
uniform float uThreshold;
void main()
{
    // 4 Abtastungen (Box), weiches Knie, gegen Glühwürmchen: Karis-Mittel
    vec3 s0 = texture (uSrc, vUv + uTexel * vec2 (-1, -1)).rgb;
    vec3 s1 = texture (uSrc, vUv + uTexel * vec2 ( 1, -1)).rgb;
    vec3 s2 = texture (uSrc, vUv + uTexel * vec2 (-1,  1)).rgb;
    vec3 s3 = texture (uSrc, vUv + uTexel * vec2 ( 1,  1)).rgb;
    float w0 = 1.0 / (1.0 + luma (s0)), w1 = 1.0 / (1.0 + luma (s1)), w2 = 1.0 / (1.0 + luma (s2)), w3 = 1.0 / (1.0 + luma (s3));
    vec3 c = (s0 * w0 + s1 * w1 + s2 * w2 + s3 * w3) / (w0 + w1 + w2 + w3);
    c = min (c, vec3 (60.0));
    float br = max (c.r, max (c.g, c.b));
    float knee = uThreshold * 0.6;
    float soft = clamp (br - uThreshold + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee + 1e-4);
    float contrib = max (soft, br - uThreshold) / max (br, 1e-4);
    o = vec4 (c * contrib, 1.0);
}
)GLSL";

        const char* downFs = R"GLSL(
in vec2 vUv; out vec4 o;
uniform sampler2D uSrc;
uniform vec2 uTexel;
void main()
{
    vec2 t = uTexel;
    vec3 a = texture (uSrc, vUv + t * vec2 (-2, -2)).rgb, b = texture (uSrc, vUv + t * vec2 (0, -2)).rgb, c = texture (uSrc, vUv + t * vec2 (2, -2)).rgb;
    vec3 d = texture (uSrc, vUv + t * vec2 (-2, 0)).rgb, e = texture (uSrc, vUv).rgb, f = texture (uSrc, vUv + t * vec2 (2, 0)).rgb;
    vec3 g = texture (uSrc, vUv + t * vec2 (-2, 2)).rgb, h = texture (uSrc, vUv + t * vec2 (0, 2)).rgb, i = texture (uSrc, vUv + t * vec2 (2, 2)).rgb;
    vec3 j = texture (uSrc, vUv + t * vec2 (-1, -1)).rgb, k = texture (uSrc, vUv + t * vec2 (1, -1)).rgb;
    vec3 l = texture (uSrc, vUv + t * vec2 (-1, 1)).rgb, m = texture (uSrc, vUv + t * vec2 (1, 1)).rgb;
    vec3 r = e * 0.125 + (a + c + g + i) * 0.03125 + (b + d + f + h) * 0.0625 + (j + k + l + m) * 0.125;
    o = vec4 (r, 1.0);
}
)GLSL";

        const char* upFs = R"GLSL(
in vec2 vUv; out vec4 o;
uniform sampler2D uSrc;
uniform vec2 uTexel;
uniform float uRadius;
void main()
{
    vec2 t = uTexel * uRadius;
    vec3 r = texture (uSrc, vUv).rgb * 4.0;
    r += (texture (uSrc, vUv + vec2 (-t.x, 0)).rgb + texture (uSrc, vUv + vec2 (t.x, 0)).rgb
        + texture (uSrc, vUv + vec2 (0, -t.y)).rgb + texture (uSrc, vUv + vec2 (0, t.y)).rgb) * 2.0;
    r += texture (uSrc, vUv - t).rgb + texture (uSrc, vUv + t).rgb + texture (uSrc, vUv + vec2 (-t.x, t.y)).rgb + texture (uSrc, vUv + vec2 (t.x, -t.y)).rgb;
    o = vec4 (r / 16.0, 1.0);
}
)GLSL";

        const char* compositeFs = R"GLSL(
in vec2 vUv; out vec4 o;
uniform sampler2D uSrc, uBloom;
uniform float uBloomAmt, uExposure, uGrain, uAberr, uVignette, uFade;
uniform vec2 uSrcTexel;
// Text über der Szene: Maske (Bildgröße), Kasten (uv), Animation
uniform sampler2D uTextTex;   // (uText/uTextOn aus dem Vorspann sind der Streifen für Szenen)
uniform float uOverlayOn, uTextAlpha, uTextBeat, uTextKick, uTextT;
uniform int uTextAnim;
uniform vec3 uTextCol;
uniform vec4 uTextBox;

vec3 aces (vec3 x)
{
    // ACES (Annäherung nach S. Hill), Eingang/Ausgang in Rec.709 linear
    const mat3 i = mat3 (0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
    const mat3 oM = mat3 (1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);
    vec3 v = i * x;
    vec3 a = v * (v + 0.0245786) - 0.000090537;
    vec3 b = v * (0.983729 * v + 0.4329510) + 0.238081;
    return clamp (oM * (a / b), 0.0, 1.0);
}

vec3 toSrgb (vec3 c) { return mix (c * 12.92, 1.055 * pow (c, vec3 (1.0 / 2.4)) - 0.055, step (0.0031308, c)); }

// bikubisch (Catmull-Rom, 9 Abtastungen) für das Hochskalieren kleiner gerenderter Szenen
vec3 sampleSharp (sampler2D t, vec2 uv)
{
    vec2 texSize = 1.0 / uSrcTexel;
    vec2 sp = uv * texSize, tp = floor (sp - 0.5) + 0.5, f = sp - tp;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2, o12 = w2 / w12;
    vec2 t0 = (tp - 1.0) * uSrcTexel, t3 = (tp + 2.0) * uSrcTexel, t12 = (tp + o12) * uSrcTexel;
    vec3 r = texture (t, vec2 (t0.x, t0.y)).rgb * w0.x * w0.y + texture (t, vec2 (t12.x, t0.y)).rgb * w12.x * w0.y + texture (t, vec2 (t3.x, t0.y)).rgb * w3.x * w0.y
           + texture (t, vec2 (t0.x, t12.y)).rgb * w0.x * w12.y + texture (t, vec2 (t12.x, t12.y)).rgb * w12.x * w12.y + texture (t, vec2 (t3.x, t12.y)).rgb * w3.x * w12.y
           + texture (t, vec2 (t0.x, t3.y)).rgb * w0.x * w3.y + texture (t, vec2 (t12.x, t3.y)).rgb * w12.x * w3.y + texture (t, vec2 (t3.x, t3.y)).rgb * w3.x * w3.y;
    return max (r, vec3 (0.0));
}

void main()
{
    vec2 uv = vUv;
    vec2 c = uv - 0.5;
    float r2 = dot (c, c);
    vec3 col;
    if (uAberr > 0.001)
    {
        vec2 off = c * r2 * uAberr * 0.05;
        col = vec3 (sampleSharp (uSrc, uv - off).r, sampleSharp (uSrc, uv).g, sampleSharp (uSrc, uv + off).b);
    }
    else
        col = sampleSharp (uSrc, uv);

    col += texture (uBloom, uv).rgb * uBloomAmt;
    col *= exp2 (uExposure);
    col *= mix (1.0, smoothstep (0.95, 0.15, sqrt (r2) * 1.1), uVignette);
    col = aces (col);
    col = toSrgb (col);

    // Filmkorn (helligkeitsabhängig) + Dither gegen Banding
    float n = hash12 (gl_FragCoord.xy + float (uFrame % 1024) * vec2 (17.3, 61.7)) + hash12 (gl_FragCoord.xy * 1.37 + float (uFrame % 977) * 3.1) - 1.0;
    float lum = luma (col);
    col += n * uGrain * 0.09 * (1.0 - lum * 0.6) * (0.3 + lum);
    col += (hash12 (gl_FragCoord.xy + 0.37 * float (uFrame % 512)) - 0.5) / 255.0;
    if (uOverlayOn > 0.5)
    {
        vec2 tuv = vec2 (uv.x, 1.0 - uv.y);
        float a = uTextAlpha;
        vec2 ctr = 0.5 * (uTextBox.xy + uTextBox.zw);
        if (uTextAnim == 1) a *= 0.55 + 0.45 * pow (1.0 - uTextBeat, 2.0) + 0.3 * uTextKick;
        else if (uTextAnim == 2) tuv = ctr + (tuv - ctr) / (1.0 + 0.07 * uTextKick + 0.02 * sin (6.2831853 * uTextBeat));
        else if (uTextAnim == 4) tuv.x = fract (tuv.x + fract (uTextT * 0.06));
        float m = texture (uTextTex, tuv).a;
        if (uTextAnim == 3)
        {
            float reveal = mix (uTextBox.x - 0.02, uTextBox.z + 0.02, clamp (fract (uTextT / 7.0) * 1.4, 0.0, 1.0));
            m *= step (tuv.x, reveal);
        }
        col = mix (col, uTextCol, clamp (m * a, 0.0, 1.0));
    }
    o = vec4 (clamp (col * (1.0 - uFade), 0.0, 1.0), 1.0);
}
)GLSL";

        const char* blitFs = R"GLSL(
in vec2 vUv; out vec4 o;
uniform sampler2D uSrc;
void main() { o = vec4 (texture (uSrc, vUv).rgb, 1.0); }
)GLSL";
    }

    //==================================================================================================================
    void FrameContext::apply (gl::Program& p) const
    {
        const auto& f = *features;
        p.set ("uTime", (float) std::fmod (time, 100000.0));
        p.set ("uRes", (float) width, (float) height);
        p.set ("uKick", juce::jlimit (0.0f, 2.0f, f.kick * intensity));
        p.set ("uKickEnv", juce::jlimit (0.0f, 2.0f, f.kickEnv * intensity));
        p.set ("uOnset", juce::jlimit (0.0f, 2.0f, f.onset * intensity));
        p.set ("uLoud", f.loudness);
        p.set ("uBass", f.bass * intensity);
        p.set ("uMid", f.mid * intensity);
        p.set ("uHigh", f.high * intensity);
        p.set ("uSnare", juce::jlimit (0.0f, 2.0f, f.snare * intensity));
        p.set ("uHat", juce::jlimit (0.0f, 2.0f, f.hat * intensity));
        p.set ("uDrums", f.drums * intensity);
        p.set ("uTonal", f.tonal * intensity);
        p.set ("uNote", juce::jlimit (0.0f, 2.0f, f.note * intensity));
        p.set ("uPitch", f.pitchHue, f.pitchAmt, f.pitchHeight);
        p.set ("uBeat", f.beatPhase);
        p.set ("uBar", f.barPhase);
        p.setArray ("uBands", f.bands.data(), AudioFeatures::numBands);
        p.setArray ("uP", params.data(), numSceneParams);
        if (extras != nullptr)
            for (auto& u : *extras)
            {
                if (u.count == 3) p.set (u.name.c_str(), u.v[0], u.v[1], u.v[2]);
                else p.set (u.name.c_str(), u.v[0]);
            }
        p.tex ("uText", 13, textTex);
        p.set ("uTextOn", textOn);
        p.set ("uIntensity", intensity);
        p.set ("uSeed", (float) (seed % 1000u));
        p.set ("uFrame", frame);
        p.tex ("uSpectrum", 14, spectrumTex);
        p.tex ("uPalette", 15, paletteTex);
    }

    //==================================================================================================================
    Engine::Engine()
    {
        paletteData.resize (256 * 3);
    }

    Engine::~Engine()   { shutdown(); }

    int Engine::sceneCount()                     { return numScenes(); }
    const SceneManifest& Engine::sceneManifest (int i)   { return fhvis::sceneManifest (i); }

    void Engine::syncSlots()
    {
        const int n = numScenes();
        for (int i = 0; i < n; ++i)
        {
            const auto* inf = &fhvis::sceneInfo (i);
            if (i >= (int) slots.size())
            {
                SceneSlot s;
                for (int k = 0; k < numSceneParams; ++k)
                    s.params[(size_t) k] = inf->params[(size_t) k].defaultValue;
                slots.push_back (std::move (s));
            }
            auto& s = slots[(size_t) i];
            if (s.infoPtr != inf)   // neu oder aktualisiert: neu anlegen (Regler bleiben)
            {
                if (s.scene != nullptr && s.initialised) s.scene->release();
                s.scene = createScene (i);
                s.initialised = false;
                s.failed = s.scene == nullptr;
                s.infoPtr = inf;
            }
        }
    }

    void Engine::setSceneUniform (int sceneIdx, const juce::String& name, int count, const float* v)
    {
        syncSlots();
        if (sceneIdx < 0 || sceneIdx >= (int) slots.size()) return;
        auto& ex = slots[(size_t) sceneIdx].extras;
        const auto n = name.toStdString();
        FrameContext::Uniform* u = nullptr;
        for (auto& x : ex) if (x.name == n) u = &x;
        if (u == nullptr) { ex.push_back ({}); u = &ex.back(); u->name = n; }
        u->count = count == 3 ? 3 : 1;
        for (int i = 0; i < u->count; ++i) u->v[i] = v[i];
    }

    void Engine::setTextOverlay (const TextOverlay& t)
    {
        if (t != textWanted) { textWanted = t; textDirty = true; }
    }

    void Engine::updateText()
    {
        if (! textDirty && textFull.w == output.w && textFull.h == output.h)
            return;
        textDirty = false;
        textShown = textWanted;
        const int w = std::max (16, output.w), h = std::max (16, output.h);
        const auto& t = textShown;
        juce::Font font (juce::FontOptions (t.font, (float) h * t.size, t.bold ? juce::Font::bold : juce::Font::plain));
        // ganzes Bild: Text an seiner Lage
        juce::Image img (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        {
            juce::Graphics g (img);
            g.setColour (juce::Colours::white);
            g.setFont (font);
            const float lineH = (float) h * t.size * 1.25f;
            float y = t.position == TextOverlay::Position::top ? (float) h * 0.08f
                    : t.position == TextOverlay::Position::bottom ? (float) h * 0.92f - lineH
                    : t.position == TextOverlay::Position::lowerThird ? (float) h * 0.70f - lineH * 0.5f
                    : ((float) h - lineH) * 0.5f;
            const auto area = juce::Rectangle<float> (0.0f, y, (float) w, lineH);
            g.drawFittedText (t.text, area.toNearestInt().reduced (w / 20, 0), juce::Justification::centred, 2, 0.6f);
            const float tw = std::min ((float) w * 0.9f, juce::GlyphArrangement::getStringWidth (font, t.text));
            textBox = { ((float) w - tw) * 0.5f / (float) w, y / (float) h, ((float) w + tw) * 0.5f / (float) w, (y + lineH) / (float) h };
        }
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
        if (textFull.w != w || textFull.h != h)
            textFull.create (w, h, GL_RGBA8, true, false);
        textFull.upload (bd.data, GL_BGRA, GL_UNSIGNED_BYTE, bd.lineStride / 4);
        // Streifen für Szenen, die den Text einbinden: Text füllt 2048 x 256
        juce::Image strip (juce::Image::ARGB, 2048, 256, true, juce::SoftwareImageType());
        {
            juce::Graphics g (strip);
            g.setColour (juce::Colours::white);
            g.setFont (juce::Font (juce::FontOptions (t.font, 200.0f, t.bold ? juce::Font::bold : juce::Font::plain)));
            g.drawFittedText (t.text, strip.getBounds().reduced (24, 20), juce::Justification::centred, 1, 0.5f);
        }
        juce::Image::BitmapData sd (strip, juce::Image::BitmapData::readOnly);
        if (textStrip.id == 0)
            textStrip.create (2048, 256, GL_RGBA8, true, true);
        textStrip.upload (sd.data, GL_BGRA, GL_UNSIGNED_BYTE, sd.lineStride / 4);
    }
    const SceneInfo& Engine::sceneInfo (int i)   { return fhvis::sceneInfo (i); }
    int Engine::sceneIndex (const juce::String& id)
    {
        for (int i = 0; i < numScenes(); ++i)
            if (id == fhvis::sceneInfo (i).id)
                return i;
        return -1;
    }

    bool Engine::init (const Options& o, juce::String& err)
    {
        shutdown();
        options = o;
        seed = o.seed;
        gl::takeError();

        GLint major = 0, minor = 0;
        glGetIntegerv (GL_MAJOR_VERSION, &major);
        glGetIntegerv (GL_MINOR_VERSION, &minor);
        glCaps.major = major; glCaps.minor = minor;
        const auto* r = (const char*) glGetString (GL_RENDERER);
        const auto* v = (const char*) glGetString (GL_VERSION);
        glCaps.renderer = r != nullptr ? r : "?";
        glCaps.version = v != nullptr ? v : "?";
        if (major * 10 + minor < 33)
        {
            err = "OpenGL 3.3 required (" + glCaps.renderer + ", " + glCaps.version + ")";
            return false;
        }
        glCaps.compute = o.allowCompute && (major * 10 + minor >= 43) && glDispatchCompute != nullptr && glBindBufferBase != nullptr;
        glCaps.floatTargets = true;
        GLint mask = 0;
        glGetIntegerv (GL_CONTEXT_PROFILE_MASK, &mask);
        glCaps.coreProfile = (mask & GL_CONTEXT_CORE_PROFILE_BIT) != 0;
        gl::takeError();
        if (! glCaps.coreProfile)
            glEnable (0x8861);   // GL_POINT_SPRITE (Kompatibilitätsprofil: sonst ist gl_PointCoord 0)
        gl::setGlslVersion (glCaps.glslVersion());

        juce::String e;
        if (! progBlend.build ("blend", fullscreenVs, blendFs, e) || ! progPrefilter.build ("prefilter", fullscreenVs, prefilterFs, e)
            || ! progDown.build ("down", fullscreenVs, downFs, e) || ! progUp.build ("up", fullscreenVs, upFs, e)
            || ! progComposite.build ("composite", fullscreenVs, compositeFs, e) || ! progBlit.build ("blit", fullscreenVs, blitFs, e))
        {
            err = e;
            return false;
        }

        paletteTex.create (256, 1, GL_RGBA16F, true, false);
        spectrumTex.create (AudioFeatures::numBins, 2, GL_R16F, true, false);

        slots.clear();
        syncSlots();
        textDirty = true;
        palFrom = palTo = glob.palette;
        palMix = 1.0f;
        ready = true;
        lastTime = -1.0;
        frameCounter = 0;
        if (gl::takeError() != GL_NO_ERROR)
            DBG ("GL error during init");
        return true;
    }

    void Engine::shutdown()
    {
        if (! ready)
            return;
        for (auto& s : slots)
            if (s.scene != nullptr && s.initialised)
                s.scene->release();
        slots.clear();
        mediaStore.releaseGl();
        hdrA.release(); hdrB.release(); hdrMix.release(); output.release();
        bloomDown.clear();
        paletteTex.release(); spectrumTex.release(); textFull.release(); textStrip.release();
        for (auto* p : { &progBlend, &progPrefilter, &progDown, &progUp, &progComposite, &progBlit })
            p->release();
        gl::releaseShared();
        ready = false;
    }

    bool Engine::ensureScene (int i)
    {
        if (i >= (int) slots.size()) syncSlots();
        if (i < 0 || i >= (int) slots.size() || slots[(size_t) i].scene == nullptr)
            return false;
        auto& s = slots[(size_t) i];
        if (s.failed || ! sceneAvailable (i))
            return false;
        if (! s.initialised)
        {
            juce::String e;
            if (! s.scene->init (glCaps, e))
            {
                s.failed = true;
                error = e;
                DBG ("scene init failed: " << e);
                return false;
            }
            s.scene->reset (seed + (uint32_t) i * 7919u);
            if (clockOffset > 0.0) s.scene->advanceClock (clockOffset);
            s.initialised = true;
        }
        return true;
    }

    void Engine::setScene (int index, float fadeSeconds)
    {
        index = juce::jlimit (0, numScenes() - 1, index);
        syncSlots();
        if (index == current && previous < 0)
            return;
        if (index == current)
            return;
        if (fadeSeconds <= 0.01f || ! ready)
        {
            current = index;
            previous = -1;
            fade = 1.0f;
            return;
        }
        previous = current;
        current = index;
        fade = 0.0f;
        fadeTime = fadeSeconds;
    }

    void Engine::setParam (int slot, float v)   { setSceneParam (current, slot, v); }

    void Engine::setSceneParam (int sceneIdx, int slot, float v)
    {
        if (sceneIdx >= 0 && sceneIdx < (int) slots.size() && slot >= 0 && slot < numSceneParams)
            slots[(size_t) sceneIdx].params[(size_t) slot] = juce::jlimit (0.0f, 1.0f, v);
    }

    float Engine::param (int sceneIdx, int slot) const
    {
        if (sceneIdx >= 0 && sceneIdx < (int) slots.size() && slot >= 0 && slot < numSceneParams)
            return slots[(size_t) sceneIdx].params[(size_t) slot];
        return 0.0f;
    }

    void Engine::setGlobals (const Globals& g)
    {
        const int newPal = juce::jlimit (0, numPalettes() - 1, g.palette);
        if (newPal != palTo)
        {
            // aktuelle Mischung als Ausgang festhalten: einfach vom Ziel aus weiterblenden
            palFrom = palMix > 0.5f ? palTo : palFrom;
            palTo = newPal;
            palMix = g.paletteFade <= 0.01f ? 1.0f : 0.0f;
            if (frameCounter == 0)   // vor dem ersten Bild: sofort
            {
                palFrom = palTo;
                palMix = 1.0f;
            }
        }
        glob = g;
    }

    void Engine::reset (uint32_t s, double offset)
    {
        seed = s;
        clockOffset = offset;
        for (size_t i = 0; i < slots.size(); ++i)
        {
            if (slots[i].initialised)
            {
                slots[i].scene->reset (seed + (uint32_t) i * 7919u);
                if (offset > 0.0) slots[i].scene->advanceClock (offset);
            }
            slots[i].lastTime = -1.0;
        }
        lastTime = -1.0;
        frameCounter = 0;
        flashEnv = 0.0f;
        previous = -1;
        fade = 1.0f;
        palFrom = palTo;
        palMix = 1.0f;
    }

    void Engine::updatePalette (float dt)
    {
        if (palMix < 1.0f)
            palMix = std::min (1.0f, palMix + dt / std::max (0.05f, glob.paletteFade));
        const float t = palMix * palMix * (3.0f - 2.0f * palMix);
        // Synth/Melodie färbt: Tonart/Akkord (Quintenzirkel) dreht die Palette leicht, stetig geglättet
        const float pitchShift = 0.12f * glob.intensity * feats.pitchY;
        bakePalette (palFrom, palTo, t, glob.hueShift + pitchShift, paletteData.data());
        std::vector<float> rgba (256 * 4);
        for (int i = 0; i < 256; ++i)
        {
            rgba[(size_t) i * 4 + 0] = paletteData[(size_t) i * 3 + 0];
            rgba[(size_t) i * 4 + 1] = paletteData[(size_t) i * 3 + 1];
            rgba[(size_t) i * 4 + 2] = paletteData[(size_t) i * 3 + 2];
            rgba[(size_t) i * 4 + 3] = 1.0f;
        }
        paletteTex.upload (rgba.data(), GL_RGBA, GL_FLOAT);
    }

    void Engine::uploadSpectrum()
    {
        float data[AudioFeatures::numBins * 2];
        for (int i = 0; i < AudioFeatures::numBins; ++i)
        {
            data[i] = feats.spectrum[(size_t) i];
            data[AudioFeatures::numBins + i] = feats.wave[(size_t) i];
        }
        spectrumTex.upload (data, GL_RED, GL_FLOAT);
    }

    void Engine::renderScene (int index, double time, float dt, gl::Target& hdr)
    {
        auto& s = slots[(size_t) index];
        FrameContext ctx;
        ctx.time = time;
        ctx.dt = dt;
        ctx.width = hdr.w;
        ctx.height = hdr.h;
        ctx.frame = frameCounter;
        ctx.features = &feats;
        ctx.params = s.params;
        ctx.intensity = glob.intensity;
        ctx.speed = glob.speed;
        ctx.beatSync = glob.beatSync;
        ctx.paletteTex = paletteTex.id;
        ctx.spectrumTex = spectrumTex.id;
        ctx.quality = options.quality;
        ctx.caps = &glCaps;
        ctx.media = &mediaStore;
        ctx.seed = seed + (uint32_t) index * 7919u;
        ctx.extras = &s.extras;
        ctx.textTex = textStrip.id;
        ctx.textOn = textShown.enabled && textShown.integrate && textShown.text.isNotEmpty() ? 1.0f : 0.0f;
        hdr.bind();
        glDisable (GL_DEPTH_TEST);
        glDisable (GL_BLEND);
        s.scene->render (ctx, hdr);
        s.lastTime = time;
        gl::check (fhvis::sceneInfo (index).id);
    }

    void Engine::render (double time, int width, int height)
    {
        if (! ready || width <= 0 || height <= 0)
            return;
        gl::setGlslVersion (glCaps.glslVersion());
        const float dt = lastTime < 0.0 ? 1.0f / 60.0f : (float) juce::jlimit (0.0, 0.1, time - lastTime);
        lastTime = time;

        syncSlots();
        mediaStore.update (time);
        // Reaktion je Stem: Merkmale für dieses Bild skalieren
        const AudioFeatures rawFeats = feats;
        {
            auto& f = feats;
            const float d = glob.drums, b = glob.bass, m = glob.melody;
            f.kick = std::min (1.0f, f.kick * d); f.kickEnv = std::min (1.0f, f.kickEnv * d); f.snare *= d; f.hat *= d; f.onset = std::min (1.0f, f.onset * d); f.drums *= d;
            f.bass = std::min (1.0f, f.bass * b);
            f.mid = std::min (1.0f, f.mid * m); f.high = std::min (1.0f, f.high * m); f.tonal = std::min (1.0f, f.tonal * m); f.note *= m;
            for (int i = 2; i < AudioFeatures::numBands; ++i) f.bands[(size_t) i] = std::min (1.0f, f.bands[(size_t) i] * m);
            for (int i = 0; i < 2; ++i) f.bands[(size_t) i] = std::min (1.0f, f.bands[(size_t) i] * b);
            for (int i = 0; i < AudioFeatures::numBins; ++i)
                f.spectrum[(size_t) i] = std::min (1.0f, f.spectrum[(size_t) i] * (i < 24 ? b : m));
            if (! glob.pitchColour) { f.pitchX = f.pitchY = 0.0f; }
            f.pitchX *= m; f.pitchY *= m;
        }
        updatePalette (dt);
        uploadSpectrum();

        const bool fading = previous >= 0;
        if (fading)
        {
            fade += dt / std::max (0.05f, fadeTime);
            if (fade >= 1.0f)
            {
                fade = 1.0f;
                previous = -1;
            }
        }

        if (! ensureScene (current))
        {
            // Szene nicht verfügbar: auf die erste funktionierende ausweichen
            for (int i = 0; i < (int) slots.size(); ++i)
                if (ensureScene (i)) { current = i; break; }
        }

        const auto scale = slots.empty() ? 1.0f : slots[(size_t) current].scene->resolutionScale (options.quality);
        const int sw = std::max (16, (int) std::lround (width * scale)), sh = std::max (16, (int) std::lround (height * scale));
        hdrA.ensure (sw, sh, GL_RGBA16F, true);
        renderScene (current, time, dt, hdrA);

        gl::Target* src = &hdrA;
        if (previous >= 0 && ensureScene (previous))
        {
            hdrB.ensure (sw, sh, GL_RGBA16F, true);
            renderScene (previous, time, dt, hdrB);
            hdrMix.ensure (sw, sh, GL_RGBA16F, true);
            hdrMix.bind();
            progBlend.use();
            progBlend.set ("uRes", (float) sw, (float) sh);
            progBlend.set ("uT", fade);
            progBlend.tex ("uA", 0, hdrB.tex());
            progBlend.tex ("uB", 1, hdrA.tex());
            progBlend.tex ("uPalette", 15, paletteTex.id);
            gl::drawFullscreen();
            src = &hdrMix;
        }

        output.ensure (width, height, GL_RGBA8, true);
        updateText();
        bloomPass (*src);
        composite (*src);
        feats = rawFeats;
        ++frameCounter;
        gl::check ("render");
    }

    void Engine::bloomPass (gl::Target& src)
    {
        // Kette: halbe Auflösung, dann jeweils halbiert bis ~16 px
        int w = std::max (8, output.w / 2), h = std::max (8, output.h / 2);
        size_t level = 0;
        while (w >= 12 && h >= 12 && level < 7)
        {
            if (bloomDown.size() <= level)
                bloomDown.push_back (std::make_unique<gl::Target>());
            bloomDown[level]->ensure (w, h, GL_RGBA16F, true);
            w /= 2; h /= 2;
            ++level;
        }
        const size_t levels = level;

        bloomDown[0]->bind();
        progPrefilter.use();
        progPrefilter.tex ("uSrc", 0, src.tex());
        progPrefilter.set ("uTexel", 0.5f / (float) bloomDown[0]->w, 0.5f / (float) bloomDown[0]->h);
        progPrefilter.set ("uThreshold", 0.85f);
        gl::drawFullscreen();

        progDown.use();
        for (size_t i = 1; i < levels; ++i)
        {
            bloomDown[i]->bind();
            progDown.tex ("uSrc", 0, bloomDown[i - 1]->tex());
            progDown.set ("uTexel", 1.0f / (float) bloomDown[i - 1]->w, 1.0f / (float) bloomDown[i - 1]->h);
            gl::drawFullscreen();
        }

        // hoch: additiv in die größere Stufe mischen
        progUp.use();
        glEnable (GL_BLEND);
        glBlendFunc (GL_ONE, GL_ONE);
        for (size_t i = levels - 1; i >= 1; --i)
        {
            bloomDown[i - 1]->bind();
            progUp.tex ("uSrc", 0, bloomDown[i]->tex());
            progUp.set ("uTexel", 1.0f / (float) bloomDown[i]->w, 1.0f / (float) bloomDown[i]->h);
            progUp.set ("uRadius", 1.0f);
            gl::drawFullscreen();
        }
        glDisable (GL_BLEND);
    }

    void Engine::composite (gl::Target& src)
    {
        // Kick-Blitz: schnelle Hülle
        flashEnv = std::max (feats.kick * glob.intensity, flashEnv * 0.85f);
        float strobe = 0.0f;
        if (glob.strobe > 0.0f)
            strobe = (feats.beatPhase < 0.12f ? 1.0f : 0.0f) * glob.strobe;

        output.bind();
        progComposite.use();
        progComposite.tex ("uSrc", 0, src.tex());
        progComposite.tex ("uBloom", 1, bloomDown[0]->tex());
        progComposite.set ("uSrcTexel", 1.0f / (float) src.w, 1.0f / (float) src.h);
        progComposite.set ("uBloomAmt", glob.bloom * glob.bloom * 0.9f + 0.03f);
        progComposite.set ("uExposure", glob.exposure + glob.flash * flashEnv * 0.55f + strobe * 1.5f);
        progComposite.set ("uGrain", glob.grain);
        progComposite.set ("uAberr", glob.aberration * (1.0f + 1.5f * feats.kick * glob.intensity));
        progComposite.set ("uVignette", glob.vignette);
        progComposite.set ("uFade", juce::jlimit (0.0f, 1.0f, glob.blackout));
        progComposite.set ("uFrame", frameCounter);
        progComposite.tex ("uPalette", 15, paletteTex.id);
        const bool textOn = textShown.enabled && ! textShown.integrate && textShown.text.isNotEmpty() && textFull.id != 0;   // eingebunden: zeichnet die Szene
        progComposite.set ("uOverlayOn", textOn ? 1.0f : 0.0f);
        progComposite.tex ("uTextTex", 2, textFull.id);
        progComposite.set ("uTextAlpha", textShown.opacity);
        progComposite.set ("uTextBeat", feats.beatPhase);
        progComposite.set ("uTextKick", feats.kick);
        progComposite.set ("uTextT", (float) std::fmod (lastTime, 10000.0));
        progComposite.set ("uTextAnim", (int) textShown.animation);
        progComposite.set ("uTextCol", textShown.colour.getFloatRed(), textShown.colour.getFloatGreen(), textShown.colour.getFloatBlue());
        progComposite.set ("uTextBox", textBox.getX(), textBox.getY(), textBox.getRight(), textBox.getBottom());
        gl::drawFullscreen();
    }

    void Engine::blitTo (GLuint fbo, int width, int height, bool letterbox)
    {
        if (output.fbo == 0)
            return;
        glBindFramebuffer (GL_FRAMEBUFFER, fbo);
        glViewport (0, 0, width, height);
        glClearColor (0, 0, 0, 1);
        glClear (GL_COLOR_BUFFER_BIT);
        int vx = 0, vy = 0, vw = width, vh = height;
        if (letterbox)
        {
            const double a = (double) output.w / output.h, b = (double) width / height;
            if (b > a) { vw = (int) std::lround (height * a); vx = (width - vw) / 2; }
            else       { vh = (int) std::lround (width / a); vy = (height - vh) / 2; }
        }
        glViewport (vx, vy, vw, vh);
        progBlit.use();
        progBlit.tex ("uSrc", 0, output.tex());
        gl::drawFullscreen();
    }

    bool Engine::readPixels (std::vector<uint8_t>& out)
    {
        if (output.fbo == 0)
            return false;
        const int w = output.w, h = output.h;
        std::vector<uint8_t> tmp ((size_t) w * h * 4);
        glBindFramebuffer (GL_READ_FRAMEBUFFER, output.fbo);
        glPixelStorei (GL_PACK_ALIGNMENT, 4);
        glReadPixels (0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, tmp.data());
        glBindFramebuffer (GL_READ_FRAMEBUFFER, 0);
        out.resize (tmp.size());
        const size_t stride = (size_t) w * 4;
        for (int y = 0; y < h; ++y)
            std::memcpy (out.data() + (size_t) y * stride, tmp.data() + (size_t) (h - 1 - y) * stride, stride);
        return gl::takeError() == GL_NO_ERROR;
    }
}
