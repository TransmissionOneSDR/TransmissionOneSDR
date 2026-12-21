#version 440

layout(location = 0) in vec3 pos;
layout(location = 1) in vec3 color;
layout(location = 2) in float dist;

layout(location = 0) out vec3 vColor;
layout(location = 1) out float vDist;

layout(std140, binding = 0) uniform buf {
    mat4 mvp;
    vec4 misc; // x = currentTime
} ubuf;

void main() {
    gl_Position = ubuf.mvp * vec4(pos, 1.0);
    vColor = color;
    vDist = dist;
}
