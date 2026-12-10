in vec2 vUv; out vec4 o;
uniform sampler2D uVelocity, uCurl, uDye;
uniform vec2 uTexel;
uniform float uCurlStrength, uDt, uBuoyancy, uTime2, uTurb;
void main()
{
    float L = texture (uCurl, vUv - vec2 (uTexel.x, 0.0)).x;
    float R = texture (uCurl, vUv + vec2 (uTexel.x, 0.0)).x;
    float T = texture (uCurl, vUv + vec2 (0.0, uTexel.y)).x;
    float B = texture (uCurl, vUv - vec2 (0.0, uTexel.y)).x;
    float C = texture (uCurl, vUv).x;
    vec2 force = 0.5 * vec2 (abs (T) - abs (B), abs (R) - abs (L));
    force /= length (force) + 1e-4;
    force *= uCurlStrength * C;
    force.y *= -1.0;
    vec2 vel = texture (uVelocity, vUv).xy;
    vel += force * uDt;
    // Auftrieb: dichter Rauch steigt, mit leichtem Querrauschen
    float dens = texture (uDye, vUv).r;
    vel.y += uBuoyancy * dens * uDt;
    float side = mix (vnoise (vec3 (vUv * 6.0, uLoopT * 0.3)), vnoise (vec3 (vUv * 6.0, (uLoopT - LOOP_T) * 0.3)), uLoopW);
    vel.x += uBuoyancy * dens * uDt * 0.6 * (side - 0.5);
    // Turbulenz: Rotation eines Rauschfelds (divergenzfrei)
    float e = 0.02;
    vec2 turb = vec2 (0.0);
    for (int k = 0; k < 2; ++k)
    {
        vec3 q = vec3 (vUv * vec2 (uTexel.y / uTexel.x, 1.0) * 1.7, (uLoopT - float (k) * LOOP_T) * 0.12);
        float n0 = gnoise (q), nx = gnoise (q + vec3 (e, 0, 0)), ny = gnoise (q + vec3 (0, e, 0));
        turb += vec2 (ny - n0, -(nx - n0)) / e * (k == 0 ? 1.0 - uLoopW : uLoopW);
    }
    vel += turb * uTurb * uDt;
    vel = clamp (vel, vec2 (-2000.0), vec2 (2000.0));
    o = vec4 (vel, 0.0, 1.0);
}
