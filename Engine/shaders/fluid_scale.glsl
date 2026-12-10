in vec2 vUv; out vec4 o;
uniform sampler2D uSource;
uniform vec4 uMul;
void main() { o = texture (uSource, vUv) * uMul; }
