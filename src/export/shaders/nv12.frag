#version 440
// Turns the finished RGB picture into NV12 (BT.709, limited range). The target is one 8-bit texture as wide as
// the picture and half as high again: the luma rows, then the rows of alternating Cb and Cr.
// Works in whole pixels: row r of the read-back data is row r of the target on every graphics API.
layout(location = 0) in vec2 ndc;
layout(location = 0) out vec4 outColor;
layout(std140, binding = 1) uniform Info {
    ivec4 info;  // x: 1 when row 0 of `rgb` is the bottom; y: unused; z, w: size of `rgb`
};
layout(binding = 2) uniform sampler2D rgb;

vec3 at(int x, int y) {
    x = clamp(x, 0, info.z - 1);
    return texelFetch(rgb, ivec2(x, info.x == 1 ? info.w - 1 - y : y), 0).rgb;
}

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    const vec3 k = vec3(0.2126, 0.7152, 0.0722);
    if (p.y < info.w) {
        outColor = vec4((16.0 + 219.0 * dot(k, at(p.x, p.y))) / 255.0, 0.0, 0.0, 1.0);
        return;
    }
    // Chroma sits on the left luma column and midway between the two rows, as players assume.
    int x = p.x & ~1, y = (p.y - info.w) * 2;
    vec3 c = (at(x - 1, y) + at(x - 1, y + 1) + 2.0 * (at(x, y) + at(x, y + 1)) + at(x + 1, y) + at(x + 1, y + 1)) / 8.0;
    float l = dot(k, c);
    float v = (p.x & 1) == 0 ? (c.b - l) / 1.8556 : (c.r - l) / 1.5748;
    outColor = vec4((128.0 + 224.0 * v) / 255.0, 0.0, 0.0, 1.0);
}
