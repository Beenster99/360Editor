#version 440
// A section's picture with its effects. Blurring has been done before; see EffectPass, which also says what the numbers mean.
layout(location = 0) in vec2 ndc;
layout(location = 0) out vec4 outColor;
layout(std140, binding = 1) uniform Info {
    vec2 size;      // of the picture, in pixels
    float yUp, seed;
    float softEdges, sharpen, glow, vignette;
    float grain, fringe, cell, grainCell;
};
layout(binding = 2) uniform sampler2D picture;
layout(binding = 3) uniform sampler2D softened;
layout(binding = 4) uniform sampler2D bright;

// Places run from 0 to 1, from the top left corner.
vec2 inTexture(vec2 p) { return vec2(p.x, yUp > 0.5 ? 1.0 - p.y : p.y); }

vec3 seen(vec2 p) {
    if (fringe <= 0.0) return textureLod(picture, inTexture(p), 0.0).rgb;
    // A cheap lens bends each colour by a different amount, more so towards the edge.
    vec2 d = p - 0.5;
    d *= dot(d, d) * 2.0 * fringe;
    return vec3(textureLod(picture, inTexture(p - d), 0.0).r, textureLod(picture, inTexture(p), 0.0).g, textureLod(picture, inTexture(p + d), 0.0).b);
}

float noise(ivec2 p) {
    uint h = uint(p.x) * 374761393u + uint(p.y) * 668265263u + uint(int(seed)) * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h = (h ^ (h >> 16)) * 2654435769u;
    return float((h ^ (h >> 15)) & 65535u) / 65535.0;
}

float grainAt(vec2 pixel) {
    vec2 p = pixel / grainCell, f = fract(p);
    ivec2 i = ivec2(floor(p));
    return mix(mix(noise(i), noise(i + ivec2(1, 0)), f.x), mix(noise(i + ivec2(0, 1)), noise(i + ivec2(1, 1)), f.x), f.y) - 0.5;
}

void main() {
    vec2 at = vec2(ndc.x, -ndc.y) * 0.5 + 0.5;
    vec2 place = at;
    vec3 c;
    if (cell > 0.0) {
        vec2 block = cell / size;
        place = (floor((at - 0.5) / block) + 0.5) * block + 0.5;
        c = vec3(0.0);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x) c += seen(clamp(place + ((vec2(x, y) + 0.5) / 4.0 - 0.5) * block, 0.0, 1.0));
        c /= 16.0;
        place = clamp(place, 0.0, 1.0);
    } else {
        c = seen(at);
        if (sharpen > 0.0) {
            vec2 r = max(1.0, min(size.x, size.y) / 1080.0) / size;
            vec3 around = vec3(0.0);
            for (int y = -1; y <= 1; ++y)
                for (int x = -1; x <= 1; ++x)
                    if (x != 0 || y != 0) around += seen(at + vec2(x, y) * r);
            c += (c - around / 8.0) * 2.0 * sharpen;
        }
    }
    c = clamp(c, 0.0, 1.0);
    // 1 in the middle of each side, and about 1.4 in the corners.
    float away = length(place * 2.0 - 1.0);
    if (softEdges > 0.0) c = mix(c, textureLod(softened, inTexture(place), 0.0).rgb, smoothstep(0.3, 0.9, away));
    if (glow > 0.0) c = 1.0 - (1.0 - c) * (1.0 - clamp(glow * textureLod(bright, inTexture(place), 0.0).rgb, 0.0, 1.0));
    if (vignette > 0.0) c *= 1.0 - vignette * smoothstep(0.35, 1.5, length(at * 2.0 - 1.0));
    if (grain > 0.0) {
        float light = clamp(dot(c, vec3(0.2126, 0.7152, 0.0722)), 0.0, 1.0);
        c += grainAt(at * size) * grain * 0.45 * (0.3 + 2.8 * light * (1.0 - light));
    }
    outColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}
