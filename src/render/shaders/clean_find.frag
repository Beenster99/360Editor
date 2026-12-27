#version 440
#extension GL_GOOGLE_include_directive : require
// Finds how things moved since the picture before, beyond what the view did: for each spot the shift that fits best.
// Starts from a rougher answer and looks around it.
#include "clean.glsl"
layout(binding = 2) uniform sampler2D now;
layout(binding = 3) uniform sampler2D before;
layout(binding = 4) uniform sampler2D rough;
layout(std140, binding = 7) uniform Search {
    vec2 hop;     // one step, as a part of the picture
    int reach;    // steps each way
    int first;    // 1 when there is no rougher answer
    vec2 spread;  // from one place that is compared to the next
    vec2 none;
};

void main() {
    result = vec4(0.0);
    if (known == 0) return;
    vec2 p = here(), from = placeBefore(p);
    vec2 guess = first == 1 ? vec2(0.0) : at(rough, p).xy;
    vec3 seen[25];
    for (int i = 0; i < 25; ++i) seen[i] = at(now, p + (vec2(i % 5, i / 5) - 2.0) * spread).rgb;
    float cost[49];
    float least = 1e9;
    ivec2 best = ivec2(0);
    int side = 2 * reach + 1;
    for (int y = -reach; y <= reach; ++y)
        for (int x = -reach; x <= reach; ++x) {
            vec2 to = from + guess + vec2(x, y) * hop;
            float sum = 0.0;
            for (int i = 0; i < 25; ++i) {
                vec3 d = abs(seen[i] - at(before, to + (vec2(i % 5, i / 5) - 2.0) * spread).rgb);
                sum += dot(d, vec3(0.3, 0.5, 0.2));
            }
            // Where nothing stands out, stay with the guess.
            sum += 25.0 * usual * 0.02 * length(vec2(x, y));
            cost[(y + reach) * side + x + reach] = sum;
            if (sum < least) { least = sum; best = ivec2(x, y); }
        }
    // Between the steps, the lowest point of a curve through the best and its neighbours.
    vec2 part = vec2(0.0);
    int c = (best.y + reach) * side + best.x + reach;
    if (abs(best.x) < reach) part.x = 0.5 * (cost[c - 1] - cost[c + 1]) / max(cost[c - 1] + cost[c + 1] - 2.0 * least, 1e-6);
    if (abs(best.y) < reach) part.y = 0.5 * (cost[c - side] - cost[c + side]) / max(cost[c - side] + cost[c + side] - 2.0 * least, 1e-6);
    if (best == ivec2(0)) part *= smoothstep(0.1, 0.3, max(abs(part.x), abs(part.y)));
    vec2 shift = guess + (vec2(best) + clamp(part, -0.5, 0.5)) * hop;
    // Standing still is the likeliest, and finding it exactly keeps a still picture sharp.
    float still = 0.0;
    for (int i = 0; i < 25; ++i) still += dot(abs(seen[i] - at(before, from + (vec2(i % 5, i / 5) - 2.0) * spread).rgb), vec3(0.3, 0.5, 0.2));
    result = vec4(still <= least * 1.1 + 25.0 * usual * 0.03 ? vec2(0.0) : shift, 0.0, 1.0);
}
