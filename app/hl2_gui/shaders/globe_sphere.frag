#version 440

layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec2 vUv;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 mvp;
    vec4 lightDir;
} ubuf;

layout(binding = 1) uniform sampler2D terrainTex;

void main() {
    vec3 n = normalize(vNormal);
    float diff = max(dot(n, ubuf.lightDir.xyz), 0.0);
    vec3 texColor = texture(terrainTex, vUv).rgb;
    vec3 lit = texColor * (0.16 + diff * 0.92);
    fragColor = vec4(clamp(lit, 0.0, 1.0), 1.0);
}
