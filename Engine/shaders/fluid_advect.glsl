in vec2 vUv; out vec4 o;
uniform sampler2D uVelocity, uSource;
uniform vec2 uSimTexel;
uniform float uDt, uDissipation;
void main()
{
    vec2 v = texture (uVelocity, vUv).xy;
    vec2 coord = vUv - uDt * v * uSimTexel;
    o = texture (uSource, coord) / (1.0 + uDissipation * uDt);
}
