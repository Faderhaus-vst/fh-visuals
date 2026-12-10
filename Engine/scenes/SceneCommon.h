#pragma once

#include "../Scene.h"
#include "../Media.h"
#include <cmath>

namespace fhvis
{
    using namespace juce::gl;

    inline const char* fullscreenVertexShader()
    {
        return R"GLSL(
out vec2 vUv;
void main()
{
    vec2 p = vec2 ((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vUv = p;
    gl_Position = vec4 (p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";
    }

    /** Glätten über dt (unabhängig von der Bildrate): Wert läuft mit Zeitkonstante tau zum Ziel. */
    inline float smoothTo (float current, float target, float dt, float tau)
    {
        return current + (target - current) * (1.0f - std::exp (-dt / std::max (1e-4f, tau)));
    }

    /** Deterministischer Zufall (xorshift), unabhängig von der Plattform. */
    struct Rng
    {
        uint32_t s = 1;
        explicit Rng (uint32_t seed = 1) : s (seed == 0 ? 1u : seed) {}
        uint32_t next()   { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
        float uniform()   { return (float) (next() >> 8) * (1.0f / 16777216.0f); }
        float range (float a, float b)   { return a + (b - a) * uniform(); }
    };

    struct Vec3 { float x = 0, y = 0, z = 0; };
    inline Vec3 operator+ (Vec3 a, Vec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
    inline Vec3 operator- (Vec3 a, Vec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
    inline Vec3 operator* (Vec3 a, float s) { return { a.x * s, a.y * s, a.z * s }; }
    inline float dot (Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    inline Vec3 cross (Vec3 a, Vec3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    inline Vec3 normalize (Vec3 a) { const float l = std::sqrt (dot (a, a)); return l > 1e-8f ? a * (1.0f / l) : Vec3 { 0, 0, 1 }; }

    /** Spaltenweise 4x4 (OpenGL). */
    struct Mat4
    {
        float m[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
        static Mat4 perspective (float fovY, float aspect, float zn, float zf)
        {
            Mat4 r; const float f = 1.0f / std::tan (fovY * 0.5f);
            for (auto& v : r.m) v = 0;
            r.m[0] = f / aspect; r.m[5] = f; r.m[10] = (zf + zn) / (zn - zf); r.m[11] = -1; r.m[14] = 2 * zf * zn / (zn - zf);
            return r;
        }
        static Mat4 lookAt (Vec3 eye, Vec3 at, Vec3 up)
        {
            const Vec3 f = normalize (at - eye), s = normalize (cross (f, up)), u = cross (s, f);
            Mat4 r;
            r.m[0] = s.x; r.m[4] = s.y; r.m[8] = s.z;
            r.m[1] = u.x; r.m[5] = u.y; r.m[9] = u.z;
            r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
            r.m[12] = -dot (s, eye); r.m[13] = -dot (u, eye); r.m[14] = dot (f, eye);
            return r;
        }
        static Mat4 rotateY (float a) { Mat4 r; r.m[0] = std::cos (a); r.m[8] = std::sin (a); r.m[2] = -std::sin (a); r.m[10] = std::cos (a); return r; }
        static Mat4 rotateX (float a) { Mat4 r; r.m[5] = std::cos (a); r.m[9] = -std::sin (a); r.m[6] = std::sin (a); r.m[10] = std::cos (a); return r; }
        static Mat4 rotateZ (float a) { Mat4 r; r.m[0] = std::cos (a); r.m[4] = -std::sin (a); r.m[1] = std::sin (a); r.m[5] = std::cos (a); return r; }
        static Mat4 scale (float s) { Mat4 r; r.m[0] = r.m[5] = r.m[10] = s; return r; }
        Mat4 operator* (const Mat4& b) const
        {
            Mat4 r;
            for (int c = 0; c < 4; ++c)
                for (int rr = 0; rr < 4; ++rr)
                {
                    float v = 0;
                    for (int k = 0; k < 4; ++k) v += m[k * 4 + rr] * b.m[c * 4 + k];
                    r.m[c * 4 + rr] = v;
                }
            return r;
        }
    };

    /** Periode der endlos animierten Rauschfelder (s), passend zu LOOP_T im Shader. */
    constexpr double loopPeriod = 600.0;

    inline double wrapTo (double v, double period)   { return v - std::floor (v / period) * period; }

    /** uLoopT/uLoopW für eine Szenenuhr t setzen (double-genau umgebrochen). */
    inline void setLoopTime (gl::Program& p, double t)
    {
        const double w = wrapTo (t, loopPeriod);
        p.set ("uLoopT", (float) w);
        p.set ("uLoopW", (float) (w / loopPeriod));
    }

    std::unique_ptr<Scene> makeFractalScene();
    std::unique_ptr<Scene> makeFluidScene();
    std::unique_ptr<Scene> makeParticleScene();
    std::unique_ptr<Scene> makeImageScene();
    std::unique_ptr<Scene> makeModelScene();
    std::unique_ptr<Scene> makeCoralScene();
    std::unique_ptr<Scene> makeSandScene();
}
