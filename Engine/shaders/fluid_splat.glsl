in vec2 vUv; out vec4 o;
uniform sampler2D uTarget;
uniform vec2 uPoint;
uniform vec4 uValue;     // Modus 0: addiert uValue * Gauß; Modus 1: radial (x) + Wirbel (y) + Richtung (zw)
uniform float uRadius, uAspect;
uniform int uMode;
void main()
{
    vec2 d = vUv - uPoint;
    d.x *= uAspect;
    float g = exp (-dot (d, d) / uRadius);
    vec4 base = texture (uTarget, vUv);
    if (uMode == 0)
        o = base + uValue * g;
    else if (uMode == 2)
    {
        // Ring: Farbe nur am Rand (der Stoß schiebt ihn auseinander → Fäden)
        float r = length (d) / sqrt (uRadius);
        float ring = exp (-pow ((r - 1.6) * 3.0, 2.0));
        o = base + uValue * ring;
    }
    else
    {
        vec2 dir = d / (length (d) + 1e-5);
        vec2 v = dir * uValue.x + vec2 (-dir.y, dir.x) * uValue.y + uValue.zw;
        o = base + vec4 (v * g, 0.0, 0.0);
    }
}
