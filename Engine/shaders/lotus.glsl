// "Lotus Engine": eine Mandala-Landschaft. Terrassenringe fallen nach außen ins Dunkle ab, jeder Ring trägt zwei
// Kränze durchbrochener Metallblätter (gefaltete Fraktal-Schlitze) und dreht gegen seine Nachbarn. Die Blätter jedes
// Rings heben sich mit seinem Frequenzband (radialer Equalizer), der Bass hebt den inneren Kranz und bläht den Kern,
// die Höhen lassen die Adern in den Blättern aufleuchten. Ein glühender Kern wirft Schatten durch die Blätter und
// Lichtstrahlen in den farbigen Dunst; Beinahe-Treffer leuchten wie bei Deep Fold.
// Endlos: Ringdrehung = Phase · ganze Zahl / Blattzahl → beim 2π-Umbruch der Phase deckungsgleich.
in vec2 vUv; out vec4 o;

const float W = 0.42;            // Ringbreite
const float MAXR = 16.0;         // Ringe bis zum Horizont
vec3 CORE;                       // Lage des Kerns
float gTrap;                     // Fraktal-Falle (Farbton/Adern)

float petalsOf (float i) { return floor (8.0 + uP[1] * 8.0) + 6.0 * i; }
float baseOf (float i)   { return -0.09 * i - 0.008 * i * i; }
float bandOf (float i)   { return spec (0.03 + i / 18.0); }
float heightOf (float i) { return (0.04 + 0.03 * uP[6] + 0.11 * bandOf (i) * uIntensity) * (1.0 + 0.8 * uMorph * exp (-i * 0.25)); }
float angleOf (vec3 p, float i, float n)
{
    float dir = mod (i, 2.0) < 1.0 ? 1.0 : -1.0;
    return atan (p.z, p.x) + dir * uPhase.x * (4.0 + 3.0 * mod (i, 3.0)) / n;
}

// gefaltete Schlitze in Blattkoordinaten (u in -1..1); Rückgabe: Abstand zum Schlitz (in u-Einheiten), Falle
float kifs (vec2 u, out float trap)
{
    vec2 f = u * vec2 (1.4, 1.1);
    float sc = 1.0;
    trap = 1e3;
    float a = 0.55 + 0.35 * uDetail + 0.15 * uMorph;
    for (int k = 0; k < 3; ++k)
    {
        f = abs (f) - vec2 (0.28, 0.42);
        f *= rot (a + 0.17 * float (k));
        f *= 1.45; sc *= 1.45;
        trap = min (trap, dot (f, f));
    }
    return (abs (f.y) - 0.3) / sc;
}

// Blatt: Linse mit gewölbter Oberseite; offen = Fraktal-Schlitze (nur nahe am Blatt ausgewertet)
float petalSdf (vec3 q, float L, float wd, float H, float tilt, bool open, out float trap)
{
    float R = (L * L + wd * wd) / (2.0 * wd), c = R - wd;
    float lens = max (length (vec2 (q.x + c, q.z)) - R, length (vec2 (q.x - c, q.z)) - R);
    float zz = clamp (q.z / L, -1.0, 1.0);
    float top = H * (1.0 - zz * zz) * (1.0 - 0.55 * abs (q.x) / wd) + q.z * tilt * H;
    float petal = max (lens, q.y - top);
    petal = max (petal, -q.y - 0.02);
    trap = 0.2;
    if (open && petal < 0.05)
    {
        float tr;
        float slot = kifs (vec2 (q.x / wd, q.z / L), tr) * min (wd, L);
        slot = max (slot, lens + 0.012);                       // Rand bleibt geschlossen
        petal = max (petal, -slot);
        trap = tr;
    }
    // Mittelrippe als feine Kerbe
    return max (petal, -(length (vec2 (q.x, q.y - top)) - 0.007));
}

float ringSdf (vec3 p, float r, float i, out int mat, out float trap)
{
    float rc = (i + 0.5) * W;
    float base = baseOf (i);
    // Terrasse (nach unten massiv), Kante mit Fase, Gravur-Rille am Innenrand
    float plate = max (p.y - base, abs (r - rc) - W * 0.5);
    plate = max (plate, (p.y - base) + (abs (r - rc) - W * 0.5) * 0.7 + 0.03);
    float groove = length (vec2 (r - i * W - 0.035, p.y - base)) - 0.018;
    plate = max (plate, -groove);
    // Blätter: äußerer Kranz + innerer, halb versetzter, steilerer Kranz
    float n = petalsOf (i);
    float s = TAU_RM / n;
    float a = angleOf (p, i, n);
    float H = heightOf (i);
    float la = mod (a + s * 0.5, s) - s * 0.5;
    float wd = min (s * rc * 0.22, 0.065);
    float petal = petalSdf (vec3 (la * r, p.y - base, r - rc), W * 0.47, wd, H, 0.25 + 0.9 * uMorph, true, trap);
    float trap2;
    float lb = mod (a, s) - s * 0.5;
    float rc2 = rc - W * 0.12;
    float H2 = H * (1.0 + 0.9 * uBassSm) + 0.015;
    float petal2 = petalSdf (vec3 (lb * r, p.y - base - 0.005, r - rc2), W * 0.3, wd * 0.62, H2, 0.6 + 0.8 * uMorph, false, trap2);
    if (petal2 < petal) { petal = petal2; trap = trap2; }
    mat = petal < plate ? 1 : 0;
    return min (plate, petal * 0.6);
}

float mapM (vec3 p, out int mat, out float ring)
{
    float r = length (p.xz);
    float i0 = floor (r / W - 0.5);
    float d = 1e5;
    mat = 0; ring = 0.0; gTrap = 1.0;
    for (int k = 0; k < 2; ++k)
    {
        float i = i0 + float (k);
        if (i < 1.0 || i > MAXR) continue;
        int m; float tr;
        float di = ringSdf (p, r, i, m, tr);
        if (di < d) { d = di; mat = m; ring = i; gTrap = tr; }
    }
    // innerster Ring: Sockel + Kern
    float sock = max (max (p.y + 0.02, r - W * 0.62), -(length (p - CORE) - 0.21));
    if (sock < d) { d = sock; mat = 0; ring = 0.0; }
    float core = length (p - CORE) - (0.14 + 0.05 * uKickEnv + 0.03 * uBassSm);
    if (core < d) { d = core; mat = 2; ring = 0.0; }
    // Ränder außerhalb des Kranzes: abfallende Ebene
    if (r > (MAXR + 1.0) * W) d = min (d, p.y - baseOf (MAXR + 1.0));
    return d;
}

float map (vec3 p) { int m; float r; return mapM (p, m, r); }

float coreShadow (vec3 p, vec3 L, float dist)
{
    float res = 1.0, t = 0.03;
    for (int i = 0; i < 20; ++i)
    {
        float h = map (p + L * t);
        res = min (res, 10.0 * h / t);
        t += clamp (h, 0.025, 0.3);
        if (res < 0.01 || t > dist - 0.3) break;
    }
    return clamp (res, 0.0, 1.0);
}

void main()
{
    CORE = vec3 (0.0, 0.14, 0.0);
    // Kamera: langsamer Umlauf, wechselnde Höhe; der Kick schiebt kurz heran
    float orbit = uPhase.y;
    float elev = 0.72 + 0.18 * sin (uPhase.z) + 0.06 * sin (uPhase.w);
    float dist = 2.7 + 0.6 * sin (uPhase.z * 2.0 + 1.0) - 0.25 * uBoost;
    vec3 ta = vec3 (0.6 * sin (uPhase.w), -0.4, 0.6 * cos (uPhase.z)) + vec3 (0.0, -0.3, 0.0) * (0.5 + 0.5 * sin (uPhase.y * 2.0));
    vec3 ro = ta + dist * vec3 (cos (elev) * sin (orbit), sin (elev), cos (elev) * cos (orbit));
    mat3 cam = rmCamera (ro, ta, uRoll * 0.2);
    vec3 rd = cam * normalize (vec3 (rmUv(), 1.15));

    float t = 0.01 * (1.0 + hash12 (gl_FragCoord.xy + float (uFrame % 64) * 13.1));
    float d = 0.0, glow = 0.0;
    bool hit = false;
    for (int i = 0; i < 300; ++i)
    {
        if (i >= uSteps) break;
        d = map (ro + rd * t);
        glow += exp (-max (d, 0.0) * 90.0) * 0.012 * (1.0 - t / 22.0);
        if (d < 0.0006 * (1.0 + t)) { hit = true; break; }
        t += d * 0.85;
        if (t > 22.0) break;
    }

    float haze = mix (0.06, 0.3, uP[5]);
    float energy = 0.6 + 0.5 * uBassSm;
    vec3 coreCol = mix (pal (0.85 + uColShift), vec3 (1.0, 0.72, 0.45), 0.5) * (1.6 + 1.4 * uTonal + 2.0 * uKickEnv + 2.5 * uFlash) * (0.4 + uP[4]) * energy;
    // Dunst mit Farbverlauf: unten warm aus dem Palettenanfang, oben kühl, Richtung Kern heller
    float coreDir = pow (max (dot (rd, normalize (CORE - ro)), 0.0), 8.0);
    vec3 fogCol = mix (pal (0.05 + uColShift), pal (0.55 + uColShift), clamp (rd.y * 1.5 + 0.5, 0.0, 1.0)) * 0.06
                + pal (0.75 + uColShift) * coreDir * (0.1 + 0.3 * uKickEnv);
    vec3 col = fogCol;
    if (! hit)
    {
        // ferner Himmel: langsam drehende Schleier (Drehung = ganze Vielfache der Phase)
        vec3 q = rd; q.xz *= rot (uPhase.x);
        float neb = vnoise (q * 3.0 + vec3 (0.0, 0.0, 1.7)) * vnoise (q * 7.0);
        col += pal (0.6 + 0.4 * neb + uColShift) * neb * neb * 0.25 * (0.5 + uHighSm);
    }

    if (hit)
    {
        vec3 p = ro + rd * t;
        int mat; float ring;
        mapM (p, mat, ring);
        float trap = gTrap;
        vec3 n = rmNormal (p, 0.0015 * (1.0 + t));
        float ao = rmAO (p, n, 0.02);
        if (mat == 2)
        {
            col = coreCol * 1.4 * (1.0 + 0.8 * vnoise (n * 6.0 + vec3 (cos (uPhase.w), sin (uPhase.w), 0.0) * 2.0));
        }
        else
        {
            float r = length (p.xz);
            // Farbton wie bei Deep Fold: Fraktal-Falle + Ring → Verlauf durch die Palette
            float tone = mat == 1 ? clamp (log (1.0 + trap * 4.0) * 0.45, 0.0, 1.0) : 0.15;
            vec3 albedo = mix (vec3 (0.55, 0.5, 0.45), pal (0.05 + 0.35 * tone + ring * 0.05 + clamp (p.y - baseOf (ring), 0.0, 0.2) * 3.5 + uColShift), 0.8 + 0.2 * uP[7]) * 0.85 + 0.02;
            if (mat == 0) albedo *= 0.55;
            vec3 emis = albedo * (0.03 + 0.22 * bandOf (ring) * uIntensity + 0.25 * uTonal + 0.15 * uKickEnv) * uP[4] * float (mat == 1);
            // Licht 1: Kern (Punktlicht mit Schatten)
            vec3 Lv = CORE - p;
            float ld = length (Lv);
            vec3 L = Lv / ld;
            float att = 1.0 / (1.0 + ld * ld * 0.35);
            float sh = coreShadow (p + n * 0.004, L, ld);
            vec3 Hh = normalize (L - rd);
            float dif = clamp (dot (n, L), 0.0, 1.0);
            float spe = pow (clamp (dot (n, Hh), 0.0, 1.0), 48.0);
            col = coreCol * att * sh * (albedo * dif * 1.4 + spe * 1.2);
            // Licht 2: Lampe an der Kamera (wie Deep Fold), fällt mit der Entfernung
            float lamp = 0.8 / (1.0 + t * t * 0.12);
            float cd = clamp (dot (n, -rd), 0.0, 1.0);
            float cs = pow (clamp (dot (reflect (rd, n), -rd), 0.0, 1.0), 40.0);
            col += albedo * cd * lamp * 0.7 * ao + pal (0.8 + uColShift) * cs * lamp * 0.8 * ao;
            // Licht 3: kühles Gegenlicht aus dem Himmel, atmet mit dem Bass
            vec3 K = normalize (vec3 (-0.4, 0.9, -0.3));
            float kd = clamp (dot (n, K), 0.0, 1.0);
            col += pal (0.6 + uColShift) * albedo * kd * 0.25 * ao * (0.5 + uBassSm);
            // Fresnel-Saum in der Gegenfarbe
            float fre = pow (1.0 - cd, 3.0);
            col += pal (0.9 + uColShift) * fre * 0.1 * lamp * ao;
            col *= ao * 0.6 + 0.4;
            col += emis;
            // Gravur-Rille leuchtet mit dem Band des Rings
            float gl = smoothstep (0.022, 0.0, abs (r - ring * W - 0.035)) * step (0.5, ring);
            col += pal (0.92 - ring * 0.04 + uColShift) * gl * (0.1 + 1.4 * bandOf (ring) * uIntensity + 1.0 * uFlash) * uP[4] / (1.0 + 0.3 * ring);
            if (mat == 1)
            {
                // Adern: Bänder der Fraktal-Falle laufen mit dem Takt durch, leuchten mit Höhen/Kick und dem Ringband
                float vein = smoothstep (0.05, 0.0, 0.5 - abs (fract (sqrt (trap) * 2.0 - uBeat + ring * 0.13) - 0.5) - 0.02);
                float pulse = 0.2 + 1.8 * uHighSm + 2.5 * uKick + 1.2 * bandOf (ring) * uIntensity;
                col += pal (0.95 - tone * 0.3 + uColShift) * vein * pulse * uP[4] * (0.6 + 0.4 * ao);
                // Blattspitzen-Glanz mit dem Kick
                col += albedo * pal (0.8 + uColShift) * fre * uKick * 0.8;
            }
            else if (ring > 0.5)
            {
                // Filigran-Einlage auf der Terrasse (gefaltete Linien je Blattsektor), leuchtet mit dem Band
                float nn = petalsOf (ring);
                float ss = TAU_RM / nn;
                float aa = angleOf (p, ring, nn);
                vec2 f = vec2 ((mod (aa, ss) / ss - 0.5) * 2.0, (r / W - ring - 0.5) * 2.0) * 1.6;
                for (int k = 0; k < 4; ++k) { f = abs (f) - vec2 (0.42, 0.25); f *= rot (0.6 + 0.2 * float (k) + 0.3 * uDetail); f *= 1.4; }
                float lace = smoothstep (0.14, 0.0, abs (f.y)) * smoothstep (0.0, 0.002, p.y - baseOf (ring) + 0.003);
                col = mix (col, col * 0.4, lace);
                col += pal (0.7 + ring * 0.03 + uColShift) * lace * (0.08 + 1.6 * bandOf (ring) * uIntensity + 0.8 * uHighSm + uFlash) * uP[4] * 0.7;
            }
        }
        // Text als Teil der Szene: läuft als leuchtende Gravur über Blätter und Terrassen der Ringe 2..4 (dreht mit dem Ring)
        if (uTextOn > 0.5 && mat != 2)
        {
            float r = length (p.xz);
            float ring2 = floor (r / W - 0.5);
            if (ring2 > 1.5 && ring2 < 4.5)
            {
                float aa = angleOf (p, ring2, petalsOf (ring2));
                float rc = (ring2 + 0.5) * W;
                float k = max (1.0, floor (TAU_RM * rc / (W * 6.5)));
                float tu = fract (aa / TAU_RM * k);
                float tv = clamp ((r - (rc - 0.5 * W)) / W, 0.0, 1.0);
                float tm = texture (uText, vec2 (1.0 - tu, tv)).a;
                col = mix (col, col * 0.15, tm * 0.85);
                col += mix (pal (0.92 + uColShift), vec3 (1.0, 0.95, 0.9), 0.5) * tm * (1.6 + 2.5 * uTonal + 2.0 * uKick + 1.5 * uFlash) * (0.5 + uP[4]);
            }
        }        col = mix (col, fogCol, 1.0 - exp (-t * haze * 0.5));
    }

    // Lichtstrahlen: Streulicht vom Kern entlang des Sichtstrahls, durch die Blätter abgeschattet
    float tEnd = hit ? t : 12.0;
    float jit = hash12 (gl_FragCoord.xy + float (uFrame % 32) * 7.3);
    vec3 scat = vec3 (0.0);
    const int NV = 6;
    for (int j = 0; j < NV; ++j)
    {
        float tj = tEnd * (float (j) + jit) / float (NV);
        vec3 pj = ro + rd * tj;
        vec3 Lv = CORE - pj;
        float ld = length (Lv);
        if (ld < 0.25) continue;
        float s = coreShadow (pj, Lv / ld, ld);
        scat += vec3 (s / (0.15 + ld * ld * 2.0)) * (tEnd / float (NV));
    }
    col += mix (coreCol, pal (0.7 + uColShift) * length (coreCol), 0.4) * scat * haze * 0.14;
    // volumetrisches Leuchten aus Beinahe-Treffern (Blattkanten, Schlitze)
    col += pal (0.7 + uColShift) * glow * (0.1 + 0.6 * uKickEnv + 0.4 * uHighSm) * (0.3 + uP[4]);
    // weiche Lichtglocke um den Kern
    vec3 w = ro - CORE;
    float b = dot (w, rd);
    float closest = length (w - rd * b);
    if (b < 0.0 && (! hit || t > -b)) col += coreCol * 0.002 / (closest * closest + 0.01);

    o = vec4 (max (col, 0.0), 1.0);
}
