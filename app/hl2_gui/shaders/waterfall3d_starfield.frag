#version 440

layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    vec2 resolution;
} ubuf;

float hash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

void main() {
    vec2 px = vUv * ubuf.resolution;
    vec3 col = vec3(0.015, 0.0, 0.035);

    for (int layer = 0; layer < 3; layer++) {
        float cell = 46.0 - float(layer) * 14.0;
        vec2 cellId = floor(px / cell);
        float h = hash(cellId + float(layer) * 17.0);
        float threshold = 0.986 - float(layer) * 0.004;
        if (h > threshold) {
            vec2 starPos = (cellId + 0.5 + (hash(cellId + 3.1) - 0.5) * 0.6) * cell;
            float d = length(px - starPos);
            float twinkle = 0.6 + 0.4 * hash(cellId + 9.7);
            float brightness = smoothstep(2.2, 0.0, d) * twinkle;
            col += vec3(brightness) * mix(vec3(0.7, 0.8, 1.0), vec3(1.0), h);
        }
    }
    fragColor = vec4(col, 1.0);
}
