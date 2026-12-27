#version 440
layout(location = 0) out vec2 uv;
layout(std140, binding = 0) uniform Place { mat4 clipCorrection; vec4 place; vec4 strength; };
void main() {
    vec2 p = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);  // +y up
    uv = vec2(p.x, 1.0 - p.y);
    gl_Position = clipCorrection * vec4(place.xy + p * place.zw, 0.0, 1.0);
}
