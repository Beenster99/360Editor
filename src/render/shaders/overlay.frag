#version 440
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
layout(std140, binding = 0) uniform Place { mat4 clipCorrection; vec4 place; vec4 strength; };
layout(binding = 1) uniform sampler2D words;
void main() { color = texture(words, uv) * strength; }
