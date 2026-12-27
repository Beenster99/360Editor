#version 440
// The picture in between two others: both bent to that moment, and mixed. See BetweenPass.
layout(location = 0) in vec2 ndc;
layout(location = 0) out vec4 outColor;
layout(std140, binding = 1) uniform Info {
    vec2 size;       // of the pictures, in pixels
    vec2 smallSize;  // of the ones the movement was found in
    float yUp;
};
layout(binding = 2) uniform sampler2D before;
layout(binding = 3) uniform sampler2D after;
layout(binding = 4) uniform sampler2D ways;   // how far aside to look: before in xy, after in zw
layout(binding = 5) uniform sampler2D share;  // how much of the first

// Between pixels, a plain look blurs. This one (Catmull-Rom, in 9 looks) keeps the picture as crisp as the real frames.
vec3 crisp(sampler2D from, vec2 uv) {
    vec2 p = uv * size, middle = floor(p - 0.5) + 0.5, f = p - middle;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2;
    vec2 at[3] = vec2[3]((middle - 1.0) / size, (middle + w2 / w12) / size, (middle + 2.0) / size);
    vec2 w[3] = vec2[3](w0, w12, w3);
    vec3 sum = vec3(0.0);
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x) sum += w[x].x * w[y].y * textureLod(from, vec2(at[x].x, at[y].y), 0.0).rgb;
    return clamp(sum, 0.0, 1.0);
}

void main() {
    vec2 uv = vec2(ndc.x, yUp > 0.5 ? ndc.y : -ndc.y) * 0.5 + 0.5;
    vec4 way = textureLod(ways, uv, 0.0) / smallSize.xyxy;
    float first = clamp(textureLod(share, uv, 0.0).r, 0.0, 1.0);
    outColor = vec4(mix(crisp(after, uv + way.zw), crisp(before, uv + way.xy), first), 1.0);
}
