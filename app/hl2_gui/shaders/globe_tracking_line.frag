#version 440

layout(location = 0) in vec3 vColor;
layout(location = 1) in float vDist;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 mvp;
    vec4 misc; // x = currentTime
} ubuf;

// Animated dash pattern - see Globe3DWidget's own trackingLineFragmentSrc
// (globe_3d_widget.cpp) for the exact same technique on the OpenGL
// renderer, kept in sync between the two.
void main() {
    const float dashLength = 0.05;
    const float gapLength = 0.045;
    const float flowSpeed = 0.5;
    float cycle = dashLength + gapLength;
    float phase = mod(vDist - ubuf.misc.x * flowSpeed, cycle);
    if (phase > dashLength) discard;
    fragColor = vec4(vColor, 0.75);
}
