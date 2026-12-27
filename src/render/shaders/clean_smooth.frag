#version 440
#extension GL_GOOGLE_include_directive : require
// Takes out the noise that is left, by averaging pixels whose surroundings look alike. The more pictures went into a pixel,
// the less there is to do.
#include "clean.glsl"
layout(binding = 2) uniform sampler2D added;

const vec2 kPlus[5] = vec2[5](vec2(0.0), vec2(1.0, 0.0), vec2(-1.0, 0.0), vec2(0.0, 1.0), vec2(0.0, -1.0));

void main() {
    vec2 p = here(), pixel = cell / size;
    vec4 middle = at(added, p);
    float left = usual * usual / max(middle.a, 1.0);  // the square of what a pixel is still off
    vec3 own[5];
    for (int i = 0; i < 5; ++i) own[i] = at(added, p + kPlus[i] * pixel).rgb;
    vec3 sum = middle.rgb, tint = middle.rgb;
    float weights = 1.0, tints = 1.0, around = (light(own[0]) + light(own[1]) + light(own[2]) + light(own[3]) + light(own[4])) / 5.0;
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
            if (x == 0 && y == 0) continue;
            vec2 q = p + vec2(x, y) * 1.4 * pixel;
            float square = 0.0;
            vec3 c = vec3(0.0);
            for (int i = 0; i < 5; ++i) {
                vec3 v = at(added, q + kPlus[i] * pixel).rgb, d = parts(v - own[i]);
                if (i == 0) c = v;
                square += dot(d, d) / 15.0;
            }
            float w = exp(-max(square - 2.0 * left, 0.0) / (0.35 * left));
            sum += c * w;
            weights += w;
            // Colour is seen less sharply, and its noise is coarser: look further.
            vec3 far = at(added, p + vec2(x, y) * 3.0 * pixel).rgb;
            float off = light(far) - around;
            w = exp(-off * off / (3.0 * left));
            vec2 other = parts(far - middle.rgb).yz;
            w *= exp(-max(dot(other, other) / 2.0 - 2.0 * left, 0.0) / (2.0 * left));
            tint += far * w;
            tints += w;
        }
    sum /= weights;
    tint /= tints;
    result = vec4(clamp(light(sum) + mix(sum - light(sum), tint - light(tint), 0.7), 0.0, 1.0), 1.0);
}
