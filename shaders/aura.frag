#version 440
#extension GL_GOOGLE_include_directive : enable

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float radius;
    float bass;
    float treble;
    float time;
    float reach;
    float corner;
    vec2 size;
    vec2 cover;  // half of its width and height
    vec2 centre;
    vec4 ink;
    mat4 bands0;
    mat4 bands1;
    mat4 bands2;
    mat4 bands3;
};

#include "hash.glsl"
#include "spectrum.glsl"
#include "window.glsl"

// Specks of dust that drift away from the cover and flash with the high tones.
float dust(vec2 p, float scale, float speed)
{
    p = p / scale + vec2(0.0, time * speed);
    vec2 cell = floor(p);
    vec2 spot = vec2(hash(cell), hash(cell + 17.0)) * 0.7 + 0.15;
    float twinkle = 0.5 + 0.5 * sin(time * (0.6 + 1.4 * hash(cell + 5.0)) + 6.28 * hash(cell + 9.0));
    float distance = length(fract(p) - spot) * scale;
    return smoothstep(1.7, 0.2, distance) * twinkle * step(0.55, hash(cell + 31.0));
}

// Where the edge of the cover lies at a distance along it from the middle of the bottom, in the right half,
// and which way it faces there.
void edgeAt(float along, float quarter, out vec2 spot, out vec2 facing)
{
    float rest = along > quarter ? 2.0 * quarter - along : along;
    vec2 inner = cover - radius;
    float angle = clamp((rest - inner.x) / radius, 0.0, 1.5707963);
    facing = vec2(sin(angle), cos(angle));
    spot = vec2(min(rest, inner.x), min(quarter - rest, inner.y)) + radius * facing;
    if (along > quarter) {
        spot.y = -spot.y;
        facing.y = -facing.y;
    }
}

// Bars growing out of the edge of the cover: bass at the bottom, high tones at the top, the same on
// both sides.
void main()
{
    vec2 p = qt_TexCoord0 * size - centre;
    vec2 q = abs(p) - cover + radius;
    float outside = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;

    // How far along the edge the nearest point of the cover lies, from the middle of the bottom.
    float straight = cover.x - radius;
    float bend = radius * 1.5707963;
    float quarter = straight + bend + cover.y - radius;
    float along = q.x <= 0.0 ? abs(p.x) : q.y <= 0.0 ? straight + bend + cover.y - radius - abs(p.y) : straight + radius * atan(q.x, q.y);
    float position = (p.y >= 0.0 ? along : 2.0 * quarter - along) / (2.0 * quarter);

    // Each bar is measured from its own place on the edge: one that stands where a side meets a corner
    // reaches into both, and unrolling the edge would tear it apart there.
    float bars = 78.0;
    float slot = position * bars;
    float pitch = 2.0 * quarter / bars;
    float width = pitch * 0.46;
    float gap = 12.0;
    float first = floor(slot - 0.5);
    float bar = 1e6;
    float level = 0.0;
    for (int i = 0; i < 2; ++i) {
        float index = clamp(first + float(i), 0.0, bars - 1.0);
        float height = levelAt((index + 0.5) / bars);
        vec2 spot;
        vec2 facing;
        edgeAt((index + 0.5) * pitch, quarter, spot, facing);
        vec2 local = vec2(abs(p.x), p.y) - spot;
        float up = clamp(dot(local, facing), gap, gap + height * reach);
        float away = length(local - facing * up) - width * 0.5;
        if (away < bar) {
            bar = away;
            level = height;
        }
    }
    float pixel = fwidth(outside);
    float solid = clamp(0.5 - bar / pixel, 0.0, 1.0) * step(0.0, outside);

    // Under a cover that lets light through the glow fades away before the sides meet: they have
    // different tones, so it would break there.
    float under = smoothstep(-radius, 0.0, outside);
    float smoothLevel = levelAt(position);
    float glow = exp(-max(outside, 0.0) / (18.0 + 90.0 * smoothLevel)) * smoothLevel * smoothLevel * under;
    glow += 0.35 * exp(-max(outside, 0.0) / (60.0 + 160.0 * bass)) * bass;

    vec3 bright = mix(ink.rgb, vec3(1.0), 0.35 + 0.4 * level);
    float specks = dust(p, 90.0, 0.10) + 0.7 * dust(p + 400.0, 58.0, 0.17);
    specks *= smoothstep(0.0, 90.0, outside) * (0.25 + 1.4 * treble);

    vec3 color = bright * solid * (0.55 + 0.45 * level) + ink.rgb * glow * 0.75 + vec3(specks);
    float alpha = clamp(max(solid * (0.55 + 0.45 * level), max(glow * 0.6, specks)), 0.0, 1.0);
    fragColor = vec4(color, alpha) * insideWindow(qt_TexCoord0, size, corner) * qt_Opacity;
}
