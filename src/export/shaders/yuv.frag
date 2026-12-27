#version 440
// Turns the finished RGB picture into what encoders take (BT.709, limited range). The target is one single-channel
// texture as wide as the picture: the luma rows, then the rows of alternating Cb and Cr, half as many for NV12 and
// P010 and just as many for P210. The last two have 10 bits in the top of 16, and as every graphics API can read
// back single bytes, each value takes two pixels of the target: its low byte, then its high one.
// Works in whole pixels: row r of the read-back data is row r of the target on every graphics API.
layout(location = 0) in vec2 ndc;
layout(location = 0) out vec4 outColor;
layout(std140, binding = 1) uniform Info {
    ivec4 info;  // x: 1 when row 0 of `rgb` is the bottom; y: a PixelLayout; z, w: size of `rgb`
};
layout(binding = 2) uniform sampler2D rgb;

vec3 at(int x, int y) {
    x = clamp(x, 0, info.z - 1);
    return texelFetch(rgb, ivec2(x, info.x == 1 ? info.w - 1 - y : y), 0).rgb;
}

// From a value on the 8-bit scale to the byte that belongs here.
vec4 code(float v) {
    float stored = v;
    if (info.y != 0) {
        int whole = int(floor(v * 4.0 + 0.5)) * 64;
        stored = float((int(gl_FragCoord.x) & 1) == 0 ? whole & 255 : whole >> 8);
    }
    return vec4(stored / 255.0, 0.0, 0.0, 1.0);
}

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    if (info.y != 0) p.x >>= 1;
    const vec3 k = vec3(0.2126, 0.7152, 0.0722);
    if (p.y < info.w) {
        outColor = code(16.0 + 219.0 * dot(k, at(p.x, p.y)));
        return;
    }
    // Chroma sits on the left luma column and, where it has half the rows, midway between two, as players assume.
    int x = p.x & ~1, y = p.y - info.w;
    vec3 c;
    if (info.y == 2) c = (at(x - 1, y) + 2.0 * at(x, y) + at(x + 1, y)) / 4.0;
    else {
        y *= 2;
        c = (at(x - 1, y) + at(x - 1, y + 1) + 2.0 * (at(x, y) + at(x, y + 1)) + at(x + 1, y) + at(x + 1, y + 1)) / 8.0;
    }
    float l = dot(k, c);
    outColor = code(128.0 + 224.0 * ((p.x & 1) == 0 ? (c.b - l) / 1.8556 : (c.r - l) / 1.5748));
}
