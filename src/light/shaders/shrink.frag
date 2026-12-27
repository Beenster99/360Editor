#version 440
// Makes one or two decoded pictures smaller, side by side, and lays the result out as encoders take it: the luma rows, then
// half as many rows of alternating Cb and Cr. Colours are not converted. As in yuv.frag, the target has one channel of 8
// bits, row r of the read-back data is row r of the target, and a value of 10 bits takes two pixels, its low byte first.
layout(location = 0) in vec2 ndc;
layout(location = 0) out vec4 outColor;
layout(std140, binding = 1) uniform Info {
    ivec4 info;  // x: 1 for 10 bits out; y: 1 for 10 bits in; z, w: size of one small picture
};
layout(binding = 2) uniform sampler2D luma0;
layout(binding = 3) uniform sampler2D chroma0;
layout(binding = 4) uniform sampler2D luma1;
layout(binding = 5) uniform sampler2D chroma1;

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    bool high = false;
    if (info.x == 1) {
        high = (p.x & 1) == 1;
        p.x >>= 1;
    }
    bool second = p.x >= info.z;
    if (second) p.x -= info.z;
    // Halfway between pixels of the large picture, so that the card averages four of them.
    float v;
    if (p.y < info.w) {
        vec2 at = (vec2(p) + 0.5) / vec2(info.zw);
        v = second ? textureLod(luma1, at, 0.0).r : textureLod(luma0, at, 0.0).r;
    } else {
        vec2 at = (vec2(p.x >> 1, p.y - info.w) + 0.5) / vec2(info.zw / 2);
        vec2 c = second ? textureLod(chroma1, at, 0.0).rg : textureLod(chroma0, at, 0.0).rg;
        v = (p.x & 1) == 0 ? c.r : c.g;
    }
    // To the 10-bit scale. P010 keeps its values in the top of 16 bits.
    v *= info.y == 1 ? 65535.0 / 64.0 : 255.0 * 4.0;
    float stored = floor(v / 4.0 + 0.5);
    if (info.x == 1) {
        int whole = int(floor(v + 0.5)) * 64;
        stored = float(high ? whole >> 8 : whole & 255);
    }
    outColor = vec4(stored / 255.0, 0.0, 0.0, 1.0);
}
