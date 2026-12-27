#version 440
// One step of a blur: a smaller copy, or a blur along one direction. See EffectPass.
layout(location = 0) in vec2 ndc;
layout(location = 0) out vec4 outColor;
layout(std140, binding = 1) uniform Info {
    vec2 hop;  // not "step": a built-in name is lost on the way to OpenGL
    float sigma, yUp, threshold, side;
};
layout(binding = 2) uniform sampler2D source;

void main() {
    vec2 uv = vec2(ndc.x, yUp > 0.5 ? ndc.y : -ndc.y) * 0.5 + 0.5;
    vec3 sum = vec3(0.0);
    if (sigma <= 0.0) {
        int n = int(side);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                vec3 c = textureLod(source, uv + ((vec2(x, y) + 0.5) / side - 0.5) * hop, 0.0).rgb;
                if (threshold > 0.0) c *= smoothstep(threshold, 1.0, max(c.r, max(c.g, c.b)));
                sum += c;
            }
        outColor = vec4(sum / (side * side), 1.0);
        return;
    }
    int reach = int(ceil(3.0 * sigma));
    float weights = 0.0;
    for (int i = -reach; i <= reach; ++i) {
        float w = exp(-0.5 * float(i * i) / (sigma * sigma));
        sum += w * textureLod(source, uv + float(i) * hop, 0.0).rgb;
        weights += w;
    }
    outColor = vec4(sum / weights, 1.0);
}
