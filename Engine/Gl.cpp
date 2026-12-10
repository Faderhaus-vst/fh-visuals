#include "Gl.h"
#include <atomic>

using namespace juce::gl;

namespace fhvis::gl
{
    namespace
    {
        std::atomic<int> errors { 0 };
        thread_local int glslVersion = 330;
        thread_local GLuint emptyVao = 0;
    }

    GLenum takeError()
    {
        GLenum first = GL_NO_ERROR;
        for (int i = 0; i < 16; ++i)
        {
            const GLenum e = glGetError();
            if (e == GL_NO_ERROR)
                break;
            if (first == GL_NO_ERROR)
                first = e;
        }
        if (first != GL_NO_ERROR)
            ++errors;
        return first;
    }

    int errorCount()   { return errors.load(); }

    void check (const char* where)
    {
        const auto e = takeError();
        if (e != GL_NO_ERROR)
            DBG ("GL error 0x" << juce::String::toHexString ((int) e) << " at " << where);
        juce::ignoreUnused (where);
    }

    int currentGlslVersion()       { return glslVersion; }
    void setGlslVersion (int v)    { glslVersion = v; }

    //==================================================================================================================
    std::string prelude (int version)
    {
        std::string s = "#version " + std::to_string (version) + " core\n";
        s += R"GLSL(
precision highp float;
precision highp int;
#define PI 3.14159265
#define TAU 6.2831853

uniform float uTime;        // Sekunden (Szenenzeit)
uniform vec2  uRes;         // Zielgröße in Pixeln
// Schlagzeug (nur echte Treffer): Impacts, Flashes, Stöße
uniform float uKick;        // 0..1, springt bei Kick/Snare auf 1 und fällt ab
uniform float uKickEnv;     // weicher Schlagzeug-Puls
uniform float uSnare, uHat; // Hüllkurven Snare/Clap, Hi-Hat
uniform float uOnset;       // 0..1 alle Schlagzeug-Anschläge inkl. Hats
uniform float uDrums;       // Schlagzeug-Aktivität
uniform float uLoud;        // 0..1 Lautheit (ganze Mischung)
// Bass-Stem und Synth/Melodie (harmonischer Anteil): Form, Wachstum, Farbe, Glow
uniform float uBass, uMid, uHigh;
uniform float uTonal;       // Stärke von Synth/Melodie/Gesang
uniform float uNote;        // Ton-Einsatz (springt auf 1)
uniform vec3  uPitch;       // x Tonart als Farbton 0..1, y Eindeutigkeit, z Tonhöhe 0..1
uniform sampler2D uText;    // Text als Streifen (Szenen, die ihn einbinden); uTextOn = 1 wenn eingeschaltet
uniform float uTextOn;
uniform float uBeat;        // Phase im Schlag 0..1
uniform float uBar;         // Phase im Takt 0..1
uniform float uBands[8];
uniform float uP[8];        // Szenen-Regler 0..1
uniform float uIntensity;   // globale Stärke der Audio-Reaktion 0..2
uniform float uSeed;
uniform int   uFrame;
uniform sampler2D uSpectrum; // 128 x 2: Zeile 0 Spektrum (log), Zeile 1 Wellenform
uniform sampler2D uPalette;  // 256 x 1, linear RGB (HDR-fähig)
// Endlos animiertes Rauschen: f(uLoopT) und f(uLoopT - LOOP_T) mit uLoopW mischen → Periode LOOP_T, kein Sprung
uniform float uLoopT, uLoopW;
#define LOOP_T 600.0

float hash11 (float p) { p = fract (p * 0.1031); p *= p + 33.33; p *= p + p; return fract (p); }
float hash12 (vec2 p) { vec3 p3 = fract (vec3 (p.xyx) * 0.1031); p3 += dot (p3, p3.yzx + 33.33); return fract ((p3.x + p3.y) * p3.z); }
vec2  hash22 (vec2 p) { vec3 p3 = fract (vec3 (p.xyx) * vec3 (0.1031, 0.1030, 0.0973)); p3 += dot (p3, p3.yzx + 33.33); return fract ((p3.xx + p3.yz) * p3.zy); }
vec3  hash33 (vec3 p3) { p3 = fract (p3 * vec3 (0.1031, 0.1030, 0.0973)); p3 += dot (p3, p3.yxz + 33.33); return fract ((p3.xxy + p3.yxx) * p3.zyx); }

float vnoise (vec3 x)
{
    vec3 i = floor (x), f = fract (x);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = hash12 (i.xy + i.z * 17.17), n100 = hash12 (i.xy + vec2 (1, 0) + i.z * 17.17);
    float n010 = hash12 (i.xy + vec2 (0, 1) + i.z * 17.17), n110 = hash12 (i.xy + vec2 (1, 1) + i.z * 17.17);
    float n001 = hash12 (i.xy + (i.z + 1.0) * 17.17), n101 = hash12 (i.xy + vec2 (1, 0) + (i.z + 1.0) * 17.17);
    float n011 = hash12 (i.xy + vec2 (0, 1) + (i.z + 1.0) * 17.17), n111 = hash12 (i.xy + vec2 (1, 1) + (i.z + 1.0) * 17.17);
    return mix (mix (mix (n000, n100, f.x), mix (n010, n110, f.x), f.y), mix (mix (n001, n101, f.x), mix (n011, n111, f.x), f.y), f.z);
}

float fbm (vec3 p)
{
    float a = 0.5, s = 0.0;
    for (int i = 0; i < 5; ++i) { s += a * vnoise (p); p = p * 2.03 + vec3 (1.7, 9.2, 3.1); a *= 0.5; }
    return s;
}

// Gradientenrauschen 3D (glatt, für Strömungsfelder)
vec3 grad3 (vec3 p) { return normalize (hash33 (p) * 2.0 - 1.0); }
float gnoise (vec3 p)
{
    vec3 i = floor (p), f = fract (p);
    vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float r = 0.0;
    float n000 = dot (grad3 (i), f), n100 = dot (grad3 (i + vec3 (1, 0, 0)), f - vec3 (1, 0, 0));
    float n010 = dot (grad3 (i + vec3 (0, 1, 0)), f - vec3 (0, 1, 0)), n110 = dot (grad3 (i + vec3 (1, 1, 0)), f - vec3 (1, 1, 0));
    float n001 = dot (grad3 (i + vec3 (0, 0, 1)), f - vec3 (0, 0, 1)), n101 = dot (grad3 (i + vec3 (1, 0, 1)), f - vec3 (1, 0, 1));
    float n011 = dot (grad3 (i + vec3 (0, 1, 1)), f - vec3 (0, 1, 1)), n111 = dot (grad3 (i + vec3 (1, 1, 1)), f - vec3 (1, 1, 1));
    r = mix (mix (mix (n000, n100, u.x), mix (n010, n110, u.x), u.y), mix (mix (n001, n101, u.x), mix (n011, n111, u.x), u.y), u.z);
    return r;
}

vec3 curlNoise (vec3 p)
{
    const float e = 0.07;
    vec3 dx = vec3 (e, 0, 0), dy = vec3 (0, e, 0), dz = vec3 (0, 0, e);
    vec3 a = vec3 (gnoise (p), gnoise (p + vec3 (31.4, 17.1, 5.3)), gnoise (p + vec3 (-11.7, 43.9, 23.2)));
    vec3 ax = vec3 (gnoise (p + dx), gnoise (p + dx + vec3 (31.4, 17.1, 5.3)), gnoise (p + dx + vec3 (-11.7, 43.9, 23.2)));
    vec3 ay = vec3 (gnoise (p + dy), gnoise (p + dy + vec3 (31.4, 17.1, 5.3)), gnoise (p + dy + vec3 (-11.7, 43.9, 23.2)));
    vec3 az = vec3 (gnoise (p + dz), gnoise (p + dz + vec3 (31.4, 17.1, 5.3)), gnoise (p + dz + vec3 (-11.7, 43.9, 23.2)));
    vec3 dX = (ax - a) / e, dY = (ay - a) / e, dZ = (az - a) / e;
    return vec3 (dY.z - dZ.y, dZ.x - dX.z, dX.y - dY.x);
}

mat2 rot (float a) { float c = cos (a), s = sin (a); return mat2 (c, s, -s, c); }

vec3 pal (float t) { return texture (uPalette, vec2 (fract (t) * 0.996 + 0.002, 0.5)).rgb; }
vec3 palClamp (float t) { return texture (uPalette, vec2 (clamp (t, 0.002, 0.998), 0.5)).rgb; }
float spec (float x) { return texture (uSpectrum, vec2 (clamp (x, 0.0, 1.0), 0.25)).r; }
float wave (float x) { return texture (uSpectrum, vec2 (clamp (x, 0.0, 1.0), 0.75)).r; }
float luma (vec3 c) { return dot (c, vec3 (0.2126, 0.7152, 0.0722)); }
)GLSL";
        return s;
    }

    //==================================================================================================================
    static GLuint compile (GLenum type, const std::string& src, const juce::String& name, juce::String& error)
    {
        const GLuint s = glCreateShader (type);
        const char* p = src.c_str();
        glShaderSource (s, 1, &p, nullptr);
        glCompileShader (s);
        GLint ok = 0;
        glGetShaderiv (s, GL_COMPILE_STATUS, &ok);
        if (! ok)
        {
            char log[4096] = {};
            glGetShaderInfoLog (s, sizeof (log) - 1, nullptr, log);
            error = name + ": " + juce::String (log);
            glDeleteShader (s);
            return 0;
        }
        return s;
    }

    static bool link (GLuint prog, const juce::String& name, juce::String& error)
    {
        glLinkProgram (prog);
        GLint ok = 0;
        glGetProgramiv (prog, GL_LINK_STATUS, &ok);
        if (! ok)
        {
            char log[4096] = {};
            glGetProgramInfoLog (prog, sizeof (log) - 1, nullptr, log);
            error = name + " (link): " + juce::String (log);
            return false;
        }
        return true;
    }

    bool Program::build (const juce::String& name, const std::string& vs, const std::string& fs, juce::String& error)
    {
        release();
        const auto pre = prelude (glslVersion);
        const GLuint v = compile (GL_VERTEX_SHADER, pre + "#define VERTEX 1\n" + vs, name + " (vs)", error);
        if (v == 0) return false;
        const GLuint f = compile (GL_FRAGMENT_SHADER, pre + "#define FRAGMENT 1\n" + fs, name + " (fs)", error);
        if (f == 0) { glDeleteShader (v); return false; }
        id = glCreateProgram();
        glAttachShader (id, v);
        glAttachShader (id, f);
        const bool ok = link (id, name, error);
        glDeleteShader (v);
        glDeleteShader (f);
        if (! ok) release();
        takeError();
        return ok;
    }

    bool Program::buildCompute (const juce::String& name, const std::string& cs, juce::String& error)
    {
        release();
        const GLuint c = compile (GL_COMPUTE_SHADER, prelude (430) + cs, name + " (cs)", error);
        if (c == 0) return false;
        id = glCreateProgram();
        glAttachShader (id, c);
        const bool ok = link (id, name, error);
        glDeleteShader (c);
        if (! ok) release();
        return ok;
    }

    void Program::release()
    {
        if (id != 0)
            glDeleteProgram (id);
        id = 0;
        locations.clear();
    }

    void Program::use() const   { glUseProgram (id); }

    GLint Program::loc (const char* n)
    {
        auto it = locations.find (n);
        if (it != locations.end())
            return it->second;
        const GLint l = glGetUniformLocation (id, n);
        locations.emplace (n, l);
        return l;
    }

    void Program::set (const char* n, float v)                              { glUniform1f (loc (n), v); }
    void Program::set (const char* n, float a, float b)                     { glUniform2f (loc (n), a, b); }
    void Program::set (const char* n, float a, float b, float c)            { glUniform3f (loc (n), a, b, c); }
    void Program::set (const char* n, float a, float b, float c, float d)   { glUniform4f (loc (n), a, b, c, d); }
    void Program::set (const char* n, int v)                                { glUniform1i (loc (n), v); }
    void Program::setArray (const char* n, const float* v, int count)       { glUniform1fv (loc (n), count, v); }
    void Program::setMat4 (const char* n, const float* m)                   { glUniformMatrix4fv (loc (n), 1, GL_FALSE, m); }
    void Program::setMat3 (const char* n, const float* m)                   { glUniformMatrix3fv (loc (n), 1, GL_FALSE, m); }

    void Program::tex (const char* n, int unit, GLuint texture, GLenum target)
    {
        glActiveTexture ((GLenum) (GL_TEXTURE0 + unit));
        glBindTexture (target, texture);
        glUniform1i (loc (n), unit);
    }

    //==================================================================================================================
    static void formatFor (GLenum internalFmt, GLenum& fmt, GLenum& type)
    {
        switch (internalFmt)
        {
            case GL_R16F:    fmt = GL_RED;  type = GL_HALF_FLOAT; break;
            case GL_R32F:    fmt = GL_RED;  type = GL_FLOAT; break;
            case GL_RG16F:   fmt = GL_RG;   type = GL_HALF_FLOAT; break;
            case GL_RG32F:   fmt = GL_RG;   type = GL_FLOAT; break;
            case GL_RGBA16F: fmt = GL_RGBA; type = GL_HALF_FLOAT; break;
            case GL_RGBA32F: fmt = GL_RGBA; type = GL_FLOAT; break;
            case GL_R8:      fmt = GL_RED;  type = GL_UNSIGNED_BYTE; break;
            default:         fmt = GL_RGBA; type = GL_UNSIGNED_BYTE; break;
        }
    }

    void Texture::create (int width, int height, GLenum internalFmt, bool linear, bool repeat, const void* data, GLenum dataFormat, GLenum dataType)
    {
        release();
        w = width; h = height; internalFormat = internalFmt;
        glGenTextures (1, &id);
        glBindTexture (GL_TEXTURE_2D, id);
        GLenum fmt, type;
        formatFor (internalFmt, fmt, type);
        if (data != nullptr) { fmt = dataFormat; type = dataType; }
        glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D (GL_TEXTURE_2D, 0, (GLint) internalFmt, w, h, 0, fmt, type, data);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    }

    void Texture::upload (const void* data, GLenum dataFormat, GLenum dataType, int rowLength)
    {
        glBindTexture (GL_TEXTURE_2D, id);
        glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei (GL_UNPACK_ROW_LENGTH, rowLength);
        glTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, w, h, dataFormat, dataType, data);
        glPixelStorei (GL_UNPACK_ROW_LENGTH, 0);
    }

    void Texture::setFilter (bool linear, bool mipmaps)
    {
        glBindTexture (GL_TEXTURE_2D, id);
        if (mipmaps)
            glGenerateMipmap (GL_TEXTURE_2D);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmaps ? GL_LINEAR_MIPMAP_LINEAR : (linear ? GL_LINEAR : GL_NEAREST));
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    }

    void Texture::release()
    {
        if (id != 0)
            glDeleteTextures (1, &id);
        id = 0; w = h = 0;
    }

    bool Target::create (int width, int height, GLenum fmt, bool linear, bool withDepth, int colours, bool repeat)
    {
        release();
        w = width; h = height; numColour = juce::jlimit (1, 2, colours);
        glGenFramebuffers (1, &fbo);
        glBindFramebuffer (GL_FRAMEBUFFER, fbo);
        GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
        for (int i = 0; i < numColour; ++i)
        {
            colour[i].create (w, h, fmt, linear, repeat);
            glFramebufferTexture2D (GL_FRAMEBUFFER, bufs[i], GL_TEXTURE_2D, colour[i].id, 0);
        }
        glDrawBuffers (numColour, bufs);
        if (withDepth)
        {
            glGenRenderbuffers (1, &depth);
            glBindRenderbuffer (GL_RENDERBUFFER, depth);
            glRenderbufferStorage (GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
            glFramebufferRenderbuffer (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
        }
        const bool ok = glCheckFramebufferStatus (GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        clear();
        return ok;
    }

    bool Target::ensure (int width, int height, GLenum fmt, bool linear, bool withDepth, int colours, bool repeat)
    {
        if (fbo != 0 && w == width && h == height && colour[0].internalFormat == fmt && numColour == colours && ((depth != 0) == withDepth))
            return false;
        create (width, height, fmt, linear, withDepth, colours, repeat);
        return true;
    }

    void Target::bind() const
    {
        glBindFramebuffer (GL_FRAMEBUFFER, fbo);
        glViewport (0, 0, w, h);
    }

    void Target::clear (float r, float g, float b, float a) const
    {
        glBindFramebuffer (GL_FRAMEBUFFER, fbo);
        glClearColor (r, g, b, a);
        glClear (GL_COLOR_BUFFER_BIT | (depth != 0 ? GL_DEPTH_BUFFER_BIT : 0));
    }

    void Target::release()
    {
        for (auto& c : colour)
            c.release();
        if (depth != 0) glDeleteRenderbuffers (1, &depth);
        if (fbo != 0) glDeleteFramebuffers (1, &fbo);
        fbo = depth = 0; w = h = 0;
    }

    void drawFullscreen()
    {
        if (emptyVao == 0)
            glGenVertexArrays (1, &emptyVao);
        glBindVertexArray (emptyVao);
        glDrawArrays (GL_TRIANGLES, 0, 3);
    }

    void releaseShared()
    {
        if (emptyVao != 0)
            glDeleteVertexArrays (1, &emptyVao);
        emptyVao = 0;
    }
}
