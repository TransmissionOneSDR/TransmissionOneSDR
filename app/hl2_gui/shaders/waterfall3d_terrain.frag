#version 440

layout(location = 0) in vec3 vColor;

layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    vec4 params;   // x=heightScale, y=horizonY, z=rowFraction, w=floor lift
    vec4 params2;  // x=exposure, y=history rows per drawn row, z=opacity, w=style (3 holographic, 4 dots, 5 lines)
    vec4 holo;     // rgb = streak foot colour, w = haze (0..1)
    vec4 holoGrid; // rgb = side wall colour, w = view width in pixels
} ubuf;

void main() {   // the vertex shader did the colouring; the lines are added together
    fragColor = vec4(vColor, ubuf.params2.z);
}
