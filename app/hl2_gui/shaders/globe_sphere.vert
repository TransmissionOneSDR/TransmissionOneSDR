#version 440

layout(location = 0) in vec3 pos;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;

layout(location = 0) out vec3 vNormal;
layout(location = 1) out vec2 vUv;

layout(std140, binding = 0) uniform buf {
    mat4 mvp;
    vec4 lightDir; // xyz used
} ubuf;

void main() {
    gl_Position = ubuf.mvp * vec4(pos, 1.0);
    vNormal = normal;
    vUv = uv;
}
