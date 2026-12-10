in vec2 vUv; out vec4 o;
uniform sampler2D uPressure, uDivergence;
uniform vec2 uTexel;
void main()
{
    float L = texture (uPressure, vUv - vec2 (uTexel.x, 0.0)).x;
    float R = texture (uPressure, vUv + vec2 (uTexel.x, 0.0)).x;
    float T = texture (uPressure, vUv + vec2 (0.0, uTexel.y)).x;
    float B = texture (uPressure, vUv - vec2 (0.0, uTexel.y)).x;
    float div = texture (uDivergence, vUv).x;
    o = vec4 ((L + R + B + T - div) * 0.25, 0.0, 0.0, 1.0);
}
