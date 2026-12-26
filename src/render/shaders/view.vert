#version 440
layout(location = 0) out vec2 ndc;  // -1..1, +y up
layout(std140, binding = 0) uniform Clip { mat4 clipCorrection; };
void main() {
    // One triangle that covers the screen.
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0;
    ndc = p;
    gl_Position = clipCorrection * vec4(p, 0.0, 1.0);
}
