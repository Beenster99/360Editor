#version 440
#extension GL_GOOGLE_include_directive : require
// Adds this picture to what the ones before showed of the same things. Alpha counts how many went into each pixel.
#include "clean.glsl"
layout(binding = 2) uniform sampler2D now;
layout(binding = 3) uniform sampler2D before;
layout(binding = 4) uniform sampler2D moved;

// Between pixels, along a curve: averaging neighbours would make the picture softer every time.
vec4 sharply(vec2 p) {
    vec2 x = p * size - 0.5, f = fract(x), base = floor(x) + 0.5;
    if (max(abs(f.x - 0.5), abs(f.y - 0.5)) > 0.49) return at(before, (floor(x + 0.5) + 0.5) / size);
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2, p0 = (base - 1.0) / size, p12 = (base + w2 / w12) / size, p3 = (base + 2.0) / size;
    vec3 sum = at(before, vec2(p0.x, p0.y)).rgb * w0.x * w0.y + at(before, vec2(p12.x, p0.y)).rgb * w12.x * w0.y + at(before, vec2(p3.x, p0.y)).rgb * w3.x * w0.y +
               at(before, vec2(p0.x, p12.y)).rgb * w0.x * w12.y + at(before, p12).rgb * w12.x * w12.y + at(before, vec2(p3.x, p12.y)).rgb * w3.x * w12.y +
               at(before, vec2(p0.x, p3.y)).rgb * w0.x * w3.y + at(before, vec2(p12.x, p3.y)).rgb * w12.x * w3.y + at(before, vec2(p3.x, p3.y)).rgb * w3.x * w3.y;
    return vec4(clamp(sum, 0.0, 1.0), at(before, p).a);
}

void main() {
    vec2 p = here();
    vec3 c = at(now, p).rgb;
    result = vec4(c, 1.0);
    if (known == 0) return;
    vec2 q = placeBefore(p) + at(moved, p).xy;
    if (!inside(q)) return;
    vec4 old = sharply(q);
    // The two should differ by noise alone. More than that, or all to one side, means something else is there now.
    vec3 mean = vec3(0.0);
    float square = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            vec2 o = vec2(x, y) * cell / size;
            vec3 d = x == 0 && y == 0 ? c - old.rgb : at(now, p + o).rgb - at(before, q + o).rgb;
            d = parts(d);
            mean += d / 9.0;
            square += dot(d, d) / 27.0;
        }
    float expected = usual * usual * (1.0 + 1.0 / max(old.a, 1.0));
    float same = exp(-0.6 * max(3.0 * dot(mean, mean) / expected - 2.5, 0.0) - 2.0 * max(square / expected - 1.5, 0.0));
    float count = min(old.a * same, 11.0);
    result = vec4((old.rgb * count + c) / (count + 1.0), count + 1.0);
}
