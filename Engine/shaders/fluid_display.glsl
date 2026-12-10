in vec2 vUv; out vec4 o;
uniform sampler2D uDye;
uniform vec2 uDyeTexel;
uniform float uLight, uColShift, uDensityGain;

// weich gefilterte Dichte (Gauß 3x3, doppelter Abstand) gegen Treppen an harten Kanten
vec4 dyeSoft (vec2 uv)
{
    vec2 t = uDyeTexel * 1.25;
    vec4 s = texture (uDye, uv) * 4.0;
    s += (texture (uDye, uv + vec2 (t.x, 0)) + texture (uDye, uv - vec2 (t.x, 0)) + texture (uDye, uv + vec2 (0, t.y)) + texture (uDye, uv - vec2 (0, t.y))) * 2.0;
    s += texture (uDye, uv + t) + texture (uDye, uv - t) + texture (uDye, uv + vec2 (t.x, -t.y)) + texture (uDye, uv + vec2 (-t.x, t.y));
    return s / 16.0;
}

void main()
{
    vec4 d = dyeSoft (vUv);
    float dens = max (d.r, 0.0) * uDensityGain;
    float coord = d.g / max (d.r, 1e-3);
    float heat = max (d.b, 0.0);

    vec2 t = uDyeTexel * 3.0;
    float dx = dyeSoft (vUv + vec2 (t.x, 0.0)).r - dyeSoft (vUv - vec2 (t.x, 0.0)).r;
    float dy = dyeSoft (vUv + vec2 (0.0, t.y)).r - dyeSoft (vUv - vec2 (0.0, t.y)).r;
    vec3 n = normalize (vec3 (-dx * 1.6 * uDensityGain, -dy * 1.6 * uDensityGain, 1.0));
    vec3 L = normalize (vec3 (-0.45, 0.65, 0.6));
    float dif = clamp (dot (n, L), 0.0, 1.0);
    float spe = pow (clamp (dot (reflect (-L, n), vec3 (0.0, 0.0, 1.0)), 0.0, 1.0), 16.0);

    float sh = 0.0;
    for (int i = 1; i <= 6; ++i)
        sh += texture (uDye, vUv + L.xy * uDyeTexel * float (i) * 7.0).r;
    float shadow = exp (-sh * 0.3 * uDensityGain);

    float a = 1.0 - exp (-dens * 1.4);
    vec3 smokeCol = palClamp (clamp (coord + uColShift * 0.5 + 0.12 * (1.0 - a), 0.05, 0.9)) * 1.4;
    vec3 lit = smokeCol * (0.4 + 0.95 * dif * mix (0.4, 1.0, shadow) * uLight + 0.3 * (1.0 - uLight));
    lit += smokeCol * spe * a * 0.45 * uLight * shadow;
    lit += smokeCol * (1.0 - a) * a * 1.2;   // dünne Ränder leuchten durch

    vec2 c = vUv - 0.5;
    vec3 bg = pal (0.04 + uColShift) * (0.03 + 0.05 * (1.0 - length (c)));
    vec3 col = mix (bg, lit, a);
    col += pal (0.8 + uColShift) * heat * (0.6 + 0.6 * a) * 2.5;
    o = vec4 (max (col, 0.0), 1.0);
}
