#version 440

layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 clipCorrect;
    vec4 params;   // x = opacity 0..1
} ubuf;

layout(binding = 1) uniform sampler2D tex;

void main()
{
    vec4 c = texture(tex, vUv);
    float a = c.a * ubuf.params.x;
    fragColor = vec4(c.rgb * a, a);   // premultiplied, matches QRhi's default blend
}
