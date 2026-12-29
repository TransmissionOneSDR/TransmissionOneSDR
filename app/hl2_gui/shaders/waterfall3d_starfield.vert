#version 440

layout(location = 0) in vec2 pos;
layout(location = 0) out vec2 vUv;

void main() {
    gl_Position = vec4(pos, 0.999, 1.0);
    vUv = pos * 0.5 + 0.5;
}
