#version 440

layout(location = 0) in vec4 vColor;
layout(location = 0) out vec4 fragColor;

// Dithering (2026-11-03): the screen has 256 levels per colour, so a gentle gradient shows flat stripes. Adding noise of up to one level, the same
// interleaved gradient noise the CPU painter uses (app/hl2_gui/dithered_gradient.hpp), makes the rounding fall either way and the stripes vanish.
float ditherNoise(vec2 p)
{
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

// Triangular: two independent noises, so the error is -1 to +1 level and the bands go completely (half a level left faint traces on a bright HDR monitor).
float ditherTriangle(vec2 p)
{
    return ditherNoise(p) + ditherNoise(p + vec2(37.0, 91.0)) - 1.0;
}

void main()
{
    float n = ditherTriangle(floor(gl_FragCoord.xy));
    // A colour that is exactly a level (a flat stretch) gets no noise, so a flat black stays black; every other value gets the full dither.
    vec3 v = vColor.rgb * 255.0;
    vec3 isFlat = vec3(1.0) - step(vec3(0.002), abs(v - floor(v + 0.5)));
    fragColor = vec4((v + n * (vec3(1.0) - isFlat)) / 255.0, vColor.a);
}
