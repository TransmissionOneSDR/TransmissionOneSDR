#version 440

// Per-vertex (binding 0, the shared static unit quad, 4 corners in
// [-0.5, 0.5]).
layout(location = 0) in vec2 corner;
// Per-instance (binding 1, one marker) - see QRhiGlobe3DWidget's own
// header remarks for why this replaces gl_PointSize/gl_PointCoord.
layout(location = 1) in vec3 instPos;
layout(location = 2) in vec3 instColor;
layout(location = 3) in float instSize;
layout(location = 4) in float instSpawnTime;

layout(location = 0) out vec3 vColor;
layout(location = 1) out vec2 vUv;

layout(std140, binding = 0) uniform buf {
    mat4 mvp;
    vec4 cameraRight; // xyz used
    vec4 cameraUp;    // xyz used
    vec4 misc;        // x = currentTime
} ubuf;

void main() {
    float pulseSize = 0.0;
    float age = ubuf.misc.x - instSpawnTime;
    const float pulseDuration = 4.0;
    if (age >= 0.0 && age < pulseDuration) {
        const float pulseCycle = 0.9;
        const float maxExtra = 14.0;
        float cyclePhase = mod(age, pulseCycle) / pulseCycle;
        float osc = abs(sin(cyclePhase * 3.14159265));
        float fadeOutT = 1.0 - age / pulseDuration;
        pulseSize = maxExtra * osc * fadeOutT;
    }

    // Distance-invariant billboard sizing - gl_PointSize (the original
    // OpenGL point-sprite technique this replaces) is a CONSTANT screen-
    // pixel size regardless of the point's distance from the camera, not
    // a world-space size that naturally shrinks/grows with perspective. A
    // naive world-space offset would do the latter (wrong), so the offset
    // is scaled by the marker's own clip-space W (proportional to view-
    // space depth) to counteract perspective foreshortening - the
    // standard "screen-space-constant-size billboard" technique.
    vec4 baseClip = ubuf.mvp * vec4(instPos, 1.0);
    float sizeScale = (instSize + pulseSize) * baseClip.w * 0.0026;
    vec3 worldPos = instPos + (corner.x * sizeScale) * ubuf.cameraRight.xyz + (corner.y * sizeScale) * ubuf.cameraUp.xyz;

    gl_Position = ubuf.mvp * vec4(worldPos, 1.0);
    vColor = instColor;
    vUv = corner + 0.5;
}
