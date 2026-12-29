#version 440

layout(location = 0) in vec2 uv;

layout(location = 0) out vec3 vColor;

layout(std140, binding = 0) uniform buf {
    vec4 params;   // x=heightScale, y=horizonY, z=rowFraction, w=floor lift
    vec4 params2;  // x=exposure, y=history rows per drawn row, z=opacity, w=style (3 holographic, 4 dots, 5 lines)
    vec4 holo;     // rgb = streak foot colour, w = haze (0..1)
    vec4 holoGrid; // rgb = side wall colour, w = view width in pixels
} ubuf;

layout(binding = 1) uniform sampler2D historyTex;

void main() {
    // Holographic: placed straight on the screen. Kind and depth come packed in uv.y (see HologramVertices).
    int kind = int(floor(uv.y * 0.5 + 0.25));   // v = kind * 2 + depth, depth 0..1
    float d = uv.y - float(kind) * 2.0;
    // Perspective: rows crowd together and everything shrinks towards the back.
    float farWidth = 0.62;   // kHologramFarWidth
    float scale = 1.0 / (1.0 + d * (1.0 / farWidth - 1.0));
    float back = (1.0 - scale) / (1.0 - farWidth);   // 0 front .. 1 back, along the screen
    float floorY = mix(-0.97, ubuf.params.y, back);
    float tall = ubuf.params.x * 1.25 * scale;
    float u = uv.x;
    float rise = 0.0;
    vec3 rgb = vec3(0.0);
    if (kind == 4) {
        // Stacked lines: one spectrum trace. It shows the strongest of all the history rows up to the next trace, so that a
        // short signal is not missed between two of them.
        float oneRow = 1.0 / 512.0;   // the history texture's rows
        int rows = clamp(int(ceil(ubuf.params.z * 512.0 / 47.0)), 1, 12);   // 47 = kStackedLineCount - 1
        float level = 0.0;
        float at = 0.0;   // the strongest row, which also gives the colour
        for (int i = 0; i < rows; ++i) {
            float v = min(d * ubuf.params.z + (float(i) + 0.5) * oneRow, ubuf.params.z - 0.5 * oneRow);
            float here = texture(historyTex, vec2(u, v)).a * 1.8;
            if (i == 0 || here > level) { level = here; at = v; }
        }
        float start = 0.22 - 0.18 * ubuf.params.w;   // HologramSignalStart: floor lift
        float signalPart = clamp((level - start) / (1.8 - start), 0.0, 1.0);
        rise = pow(signalPart, 0.9) * tall;
        // The noise is a faint line in the foot colour; a signal takes its own colour and brightens with its height.
        vec3 colour = mix(ubuf.holo.rgb, texture(historyTex, vec2(u, at)).rgb, smoothstep(0.02, 0.20, signalPart));
        colour /= clamp(max(colour.r, max(colour.g, colour.b)), 0.25, 1.0);
        rgb = colour * (0.30 + 0.70 * pow(signalPart, 0.6)) * (1.0 - 0.45 * d) * (1.0 - ubuf.holo.w * d);
    } else if (kind >= 2) {
        // Grid. A rail's u carries its height: below 0 = left wall, above 1 = right wall.
        float railHeight = 1.0;
        if (u < 0.0) { railHeight = -u; u = 0.0; }
        else if (u > 1.0) { railHeight = u - 1.0; u = 1.0; }
        if (kind == 3) rise = railHeight * tall;   // the top rail is the top of the level range (see HologramDbAtHeight)
        rgb = ubuf.holoGrid.rgb * 0.80 * (1.0 - 0.88 * d) * (1.0 - 0.3 * ubuf.holo.w * d);   // the receiver's accent colour, fading gently to the back
    } else {
        // In units of the colour range; the headroom (kHologramHeadroom) lets strong signals go on rising above its top.
        float level = texture(historyTex, vec2(u, d * ubuf.params.z)).a * 1.8;
        float at = d * ubuf.params.z;   // the history row this streak shows
        // With more history than drawn rows, look through every row up to the next one. Only a clear rise above this row's own
        // level is taken (a brief signal), so that the noise looks as it did.
        if (ubuf.params2.y > 1.0) {
            float first = floor(d * ubuf.params.z * 512.0);   // the history texture's rows
            float last = ubuf.params.z * 512.0 - 0.5;
            int rows = min(int(ceil(ubuf.params2.y)) + 1, 13);
            float peak = level;
            float peakAt = at;
            for (int i = 0; i < rows; ++i) {
                float v = min(first + float(i) + 0.5, last) / 512.0;
                float here = texture(historyTex, vec2(u, v)).a * 1.8;
                if (here > peak) { peak = here; peakAt = v; }
            }
            float rises = smoothstep(0.10, 0.22, peak - level);
            level = mix(level, peak, rises);
            if (rises > 0.5) at = peakAt;
        }
        // The nearest quarter is softened: with nothing in front of them, each small jump in the noise stood out there as an
        // upright tooth of a comb. Heights are evened out with the neighbours' (a clear peak, well above them, is left as it
        // is), and the very front is drawn a little fainter.
        float front = 1.0 - smoothstep(0.0, 0.25, d);
        if (front > 0.0) {
            float around = level;
            for (int i = 1; i <= 3; ++i) {
                float off = float(i) / 512.0;   // the history texture's columns
                around += (texture(historyTex, vec2(u - off, at)).a + texture(historyTex, vec2(u + off, at)).a) * 1.8;
            }
            around /= 7.0;
            level = mix(level, around, front * (1.0 - smoothstep(0.08, 0.22, level - around)));
        }
        float start = 0.22 - 0.18 * ubuf.params.w;   // HologramSignalStart: floor lift
        float signalPart = clamp((level - start) / (1.8 - start), 0.0, 1.0);
        float strength = pow(signalPart, 0.9);
        // The noise floor: a scatter of short dots, which moves with the data as the history scrolls.
        float chance = fract(sin(level * 917.31 + u * 413.17) * 43758.5453);
        bool dotHere = chance < level * 0.30 + 0.01;
        float size = signalPart > 0.0 ? strength * tall + 0.006 * scale : (dotHere ? 0.007 * scale : 0.0);
        if (kind == 1) rise = size;
        // Colours from the terrain gradient: its foot colour at the floor, the signal's own colour at the tip. Dark gradient
        // colours are brightened (hue kept), or they would not show as thin lines on black.
        vec3 colour = (kind == 1 && signalPart > 0.0) ? texture(historyTex, vec2(u, at)).rgb : ubuf.holo.rgb;
        colour /= clamp(max(colour.r, max(colour.g, colour.b)), 0.25, 1.0);
        // Many rows add up behind each other, so each line is faint; its foot fainter than its tip, which keeps it see-through.
        // Brightness rises faster than height at the weak end, so weak signals can be seen. (There is a streak on every pixel.)
        float glow = pow(signalPart, 0.5);
        float bright = signalPart > 0.0 ? (kind == 1 ? 0.22 + glow * 0.50 : 0.02 + glow * 0.07) : (dotHere ? 0.30 + level * 0.8 : 0.0);
        if (int(ubuf.params2.w + 0.5) == 4) {
            // Dots: only a short mark at the top of each streak, in the signal's own colour. Some of the weaker ones are left
            // out (a fixed scatter) so that the view stays open; a clear signal keeps every one.
            float markLength = 0.018 * scale;
            float scatter = fract(sin(u * 7431.7 + d * 5179.3) * 24634.6345);
            bool shown = signalPart > 0.30 || (signalPart > 0.0 ? scatter < 0.20 + signalPart : dotHere);
            rise = shown ? (kind == 1 ? size : max(size - markLength, 0.0)) : 0.0;
            if (signalPart > 0.0) colour = texture(historyTex, vec2(u, at)).rgb;
            colour /= clamp(max(colour.r, max(colour.g, colour.b)), 0.25, 1.0);
            bright = shown ? (signalPart > 0.0 ? 0.40 + glow * 0.60 : 0.28 + level * 0.5) : 0.0;
        }
        rgb = colour * bright * ubuf.params2.x * (1.0 - 0.35 * front) * (1.0 - ubuf.holo.w * d);   // params2.x = HologramExposure
    }
    float x = (u - 0.5) * 2.0 * scale;
    // Each streak on the middle of a screen pixel, at every depth (holoGrid.w = the view's width in pixels): a one-pixel line
    // lying across two pixels shows darker, which made dark patches and a moire.
    if (kind < 2 && ubuf.holoGrid.w > 0.0) x = (floor((x * 0.5 + 0.5) * ubuf.holoGrid.w) + 0.5) / ubuf.holoGrid.w * 2.0 - 1.0;
    gl_Position = vec4(x, floorY + rise, 0.5, 1.0);
    vColor = rgb;
}
