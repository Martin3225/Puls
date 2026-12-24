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

#include "spectrum.glsl"
#include "window.glsl"

float hash(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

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

    float bars = 78.0;
    float slot = position * bars;
    float index = floor(slot);
    float pitch = 2.0 * quarter / bars;
    // Corners spread the bars out like a fan.
    float spread = q.x > 0.0 && q.y > 0.0 ? (radius + max(outside, 0.0)) / radius : 1.0;
    float level = levelAt((index + 0.5) / bars);
    float width = pitch * 0.46;
    float gap = 12.0;
    float height = level * reach;
    vec2 local = vec2((slot - index - 0.5) * pitch * spread, outside - gap);
    float bar = length(vec2(local.x, local.y - clamp(local.y, 0.0, height))) - width * 0.5;
    float pixel = fwidth(outside);
    float solid = clamp(0.5 - bar / pixel, 0.0, 1.0) * step(0.0, outside);

    float smoothLevel = levelAt(position);
    float glow = exp(-max(outside, 0.0) / (18.0 + 90.0 * smoothLevel)) * smoothLevel * smoothLevel;
    glow += 0.35 * exp(-max(outside, 0.0) / (60.0 + 160.0 * bass)) * bass;

    vec3 bright = mix(ink.rgb, vec3(1.0), 0.35 + 0.4 * level);
    float specks = dust(p, 90.0, 0.10) + 0.7 * dust(p + 400.0, 58.0, 0.17);
    specks *= smoothstep(0.0, 90.0, outside) * (0.25 + 1.4 * treble);

    vec3 color = bright * solid * (0.55 + 0.45 * level) + ink.rgb * glow * 0.75 + vec3(specks);
    float alpha = clamp(max(solid * (0.55 + 0.45 * level), max(glow * 0.6, specks)), 0.0, 1.0);
    fragColor = vec4(color, alpha) * insideWindow(qt_TexCoord0, size, corner) * qt_Opacity;
}
