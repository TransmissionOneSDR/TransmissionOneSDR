#version 440

layout(location = 0) in vec3 vColor;
layout(location = 1) in vec2 vUv;
layout(location = 0) out vec4 fragColor;

// Fake-sphere shading, 2026-09-09 (user: "3D pins for the spotting" ->
// "bigger/more distinct glowing markers", not full 3D pin geometry) - see
// Globe3DWidget's own markerFragmentSrc (globe_3d_widget.cpp) for the exact
// same technique on the OpenGL renderer, kept in sync between the two -
// reconstructs a fake unit-sphere normal from the billboard's own flat UV
// offset (z solved from x^2+y^2+z^2=1) and lights it with a fixed upper-left
// key light plus a small specular highlight - a real depth/glow cue with
// zero new geometry, just a different fragment coloring on the same quad
// this file's own vertex shader already builds.
void main() {
    vec2 c = vUv - vec2(0.5);
    float r2 = dot(c, c);
    if (r2 > 0.25) discard;

    vec3 normal = normalize(vec3(c.x * 2.0, -c.y * 2.0, sqrt(max(0.0, 1.0 - r2 * 4.0))));
    vec3 lightDir = normalize(vec3(-0.4, 0.6, 0.7));
    float diffuse = max(dot(normal, lightDir), 0.0);
    vec3 shaded = vColor * (0.45 + diffuse * 0.75);
    float specular = pow(max(dot(normal, normalize(lightDir + vec3(0.0, 0.0, 1.0))), 0.0), 24.0) * 0.6;
    shaded += vec3(specular);

    float alpha = smoothstep(0.5, 0.42, sqrt(r2));
    fragColor = vec4(shaded, alpha);
}
