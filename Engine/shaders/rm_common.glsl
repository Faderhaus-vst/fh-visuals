// Gemeinsame Teile der Raymarching-Szenen (vor dem Szenen-Shader eingefügt)
uniform float uFlight, uPeriod, uMorph, uBoost, uRoll, uFlash, uBassSm, uHighSm, uColShift, uDetail;
uniform vec4 uPhase;
uniform int uSteps;

float map (vec3 p);   // Szene

const float TAU_RM = 6.2831853;
// periodische Bahnen: k-fache Grundfrequenz der Weltperiode
float pw (float z, float k) { return sin (z * TAU_RM * k / uPeriod); }
float pwc (float z, float k) { return cos (z * TAU_RM * k / uPeriod); }

vec3 rmNormal (vec3 p, float e)
{
    vec2 k = vec2 (1.0, -1.0) * e;
    return normalize (k.xyy * map (p + k.xyy) + k.yyx * map (p + k.yyx) + k.yxy * map (p + k.yxy) + k.xxx * map (p + k.xxx));
}

float rmAO (vec3 p, vec3 n, float s)
{
    float occ = 0.0, w = 1.0;
    for (int i = 1; i <= 5; ++i)
    {
        float h = s * float (i * i);
        occ += (h - map (p + n * h)) * w;
        w *= 0.6;
    }
    return clamp (1.0 - occ / (s * 6.0), 0.0, 1.0);
}

float rmShadow (vec3 ro, vec3 rd, float tmin, float tmax, float k)
{
    float res = 1.0, t = tmin;
    for (int i = 0; i < 40; ++i)
    {
        float h = map (ro + rd * t);
        res = min (res, k * h / t);
        t += clamp (h, 0.02, 0.4);
        if (res < 0.01 || t > tmax) break;
    }
    return clamp (res, 0.0, 1.0);
}

mat3 rmCamera (vec3 ro, vec3 ta, float roll)
{
    vec3 f = normalize (ta - ro);
    vec3 up = vec3 (sin (roll), cos (roll), 0.0);
    vec3 r = normalize (cross (f, up));
    vec3 u = cross (r, f);
    return mat3 (r, u, f);
}

float sdBox (vec3 p, vec3 b) { vec3 q = abs (p) - b; return length (max (q, 0.0)) + min (max (q.x, max (q.y, q.z)), 0.0); }
float sdBox2 (vec2 p, vec2 b) { vec2 q = abs (p) - b; return length (max (q, 0.0)) + min (max (q.x, q.y), 0.0); }
float smin (float a, float b, float k) { float h = clamp (0.5 + 0.5 * (b - a) / k, 0.0, 1.0); return mix (b, a, h) - k * h * (1.0 - h); }

// Bildschirm-Koordinaten mit leichter Linsenverzerrung
vec2 rmUv()
{
    vec2 uv = (gl_FragCoord.xy - 0.5 * uRes) / uRes.y;
    return uv * (1.0 + 0.04 * dot (uv, uv));
}
