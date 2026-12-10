
in vec2 vUv; out vec4 o;
uniform vec3 uCam, uFwd, uRight, uUp;
uniform float uFold, uTwistA, uMorph, uVeins, uHaze, uColShift, uScale, uFov;
uniform int uSteps, uIter;
uniform float uPathZ;

// Spiegel-Umbruch der Flugachse (Periode 2·512): Welt und Bahn stetig, Koordinaten bleiben klein (Präzision)
float triZ (float z) { return 512.0 - abs (mod (z, 1024.0) - 512.0); }
float triP (float z, float period) { float h = 0.5 * period; return h - abs (mod (z, period) - h); }

vec2 path (float z) { return vec2 (sin (z * 0.071) * 2.6 + sin (z * 0.023 + 1.3) * 3.1, cos (z * 0.053) * 1.9 + sin (z * 0.031) * 1.2); }

vec4 trapOut;

// Apollonisch gefaltete Räume (Kugel-Inversion in wiederholten Zellen) + leichte Drehung je Stufe.
// uScale (1.0..1.45) verändert die Architektur stark: der Kick schiebt ihn.
float de (vec3 p0)
{
    vec3 p = p0;
    // Das Faltungsfraktal hat nur nahe seiner Mitte Struktur: Flugachse dafür kurz spiegeln (Periode 1024/28, teilt
    // die CPU-Periode 1024 → stetig), Bahn, Drehung und ein langsamer Versatz laufen über die lange Achse → jeder
    // Durchgang schneidet die Faltung anders.
    float zf = triP (p.z, 1024.0 / 28.0);
    p.z = triZ (p.z);
    p.xy -= path (p.z);
    float tunnelD = length (p.xy * vec2 (0.9, 1.0)) - (0.22 + 0.06 * sin (p.z * 0.31));
    p.xy *= rot (p.z * 0.02 * uTwistA + 0.6 * sin (p.z * 0.0123));
    vec2 drift = vec2 (sin (p.z * 0.0491), sin (p.z * 0.0307)) * 0.35;
    p = vec3 (zf + drift.x, p.y + 0.5 + drift.y, p.x + 0.3) * 0.85;
    // Pseudo-Klein-Faltung: Box-Klemme + Kugel-Inversion, ergibt Höhlen, Bögen, Säulen
    vec3 cs = vec3 (0.808 + 0.10 * uMorph, 0.80 - 0.05 * uMorph, 1.137 + 0.08 * uMorph) * (uScale - 0.2);
    float f = 1.0;
    vec4 trap = vec4 (1e5);
    for (int i = 0; i < 14; ++i)
    {
        if (i >= uIter + 3) break;
        p = 2.0 * clamp (p, -cs, cs) - p;
        float r2 = dot (p, p);
        float k = max (1.0 / r2, 1.0);
        p *= k;
        f *= k;
        p.xy *= rot (uFold * 0.3);
        trap = min (trap, vec4 (abs (p), r2));
    }
    trapOut = trap;
    float rxy = length (p.xy);
    float d = max (rxy - 0.92784, abs (rxy * p.z) / length (p) - 0.012) / f;
    return max (d / 0.85, -tunnelD);
}

vec3 calcNormal (vec3 p, float eps)
{
    vec2 e = vec2 (1.0, -1.0) * eps;
    return normalize (e.xyy * de (p + e.xyy) + e.yyx * de (p + e.yyx) + e.yxy * de (p + e.yxy) + e.xxx * de (p + e.xxx));
}

float calcAO (vec3 p, vec3 n, float t)
{
    float occ = 0.0, w = 1.0;
    float s = 0.012 + 0.004 * t;
    for (int i = 1; i <= 5; ++i)
    {
        float h = s * float (i * i);
        occ += (h - de (p + n * h)) * w;
        w *= 0.6;
    }
    return clamp (1.0 - occ / (s * 6.0), 0.0, 1.0);
}

void main()
{
    vec2 frag = gl_FragCoord.xy;
    vec2 uv = (frag - 0.5 * uRes) / uRes.y;
    uv *= 1.0 + 0.05 * dot (uv, uv);
    vec3 rd = normalize (uFwd * uFov + uRight * uv.x + uUp * uv.y);
    vec3 ro = uCam;
    float pixel = 1.2 / (uRes.y * uFov);

    float t = 0.01 * (1.0 + hash12 (frag + float (uFrame % 64) * 13.1));
    float glow = 0.0;
    bool hit = false;
    vec4 trap = vec4 (0.0);
    for (int i = 0; i < 400; ++i)
    {
        if (i >= uSteps) break;
        vec3 p = ro + rd * t;
        float d = de (p);
        glow += exp (-max (d, 0.0) * 60.0) * 0.02 * (1.0 - t / 14.0);
        if (d < pixel * t) { hit = true; trap = trapOut; break; }
        if (t > 14.0) break;
        t += d * 0.9;
    }

    float hazeK = mix (0.04, 0.3, uHaze);
    float fwdGlow = pow (max (dot (rd, uFwd), 0.0), 6.0);
    vec3 fogCol = pal (0.06 + uColShift) * 0.05 + pal (0.55 + uColShift) * fwdGlow * (0.12 + 0.3 * uKickEnv);
    vec3 col = fogCol;
    if (hit)
    {
        vec3 p = ro + rd * t;
        vec3 n = calcNormal (p, max (0.0003, pixel * t * 0.7));
        float ao = calcAO (p, n, t);
        // Licht: Lampe an der Kamera (fällt mit der Entfernung) + Gegenlicht aus der Tiefe
        float lamp = 2.2 / (1.0 + t * t * 0.35);
        float dif = clamp (dot (n, -rd), 0.0, 1.0);
        vec3 back = normalize (uFwd + uUp * 0.4);
        float rim = pow (clamp (1.0 + dot (rd, n), 0.0, 1.0), 3.0);
        float bk = clamp (dot (n, back), 0.0, 1.0);
        float spe = pow (clamp (dot (reflect (rd, n), -rd), 0.0, 1.0), 40.0);

        float tone = clamp (sqrt (trap.w) * 0.6, 0.0, 1.0);
        vec3 albedo = pal (0.2 + 0.6 * tone + uColShift) * 0.8 + 0.02;
        col = albedo * (dif * lamp * 1.6 + 0.05) * ao;
        col += pal (0.8 + uColShift) * spe * lamp * 2.0 * ao;
        col += pal (0.65 + uColShift) * bk * 0.25 * ao * (0.4 + uBass);
        col += pal (0.9 + uColShift) * rim * 0.35 * lamp * ao;

        // Adern: dünne Bänder der Orbit-Falle, laufen als Wellen durch (Takt), leuchten mit Höhen/Kick
        float vein = smoothstep (0.06, 0.0, abs (fract (trap.y * 4.0 + p.z * 0.25 - uBeat) - 0.5) - 0.42);
        float pulse = 0.25 + 1.6 * uHigh + 3.0 * uKick + 0.6 * uOnset;
        col += pal (0.95 + uColShift - tone * 0.25) * vein * uVeins * pulse * ao * 1.6;

        col = mix (col, fogCol, 1.0 - exp (-t * hazeK));
    }
    // volumetrisches Leuchten aus Beinahe-Treffern
    col += pal (0.7 + uColShift) * glow * (0.12 + uKickEnv * 0.6 + uOnset * 0.3) * (0.3 + uVeins);
    o = vec4 (max (col, 0.0), 1.0);
}
