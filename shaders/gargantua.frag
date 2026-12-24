#version 440
#extension GL_GOOGLE_include_directive : enable

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float bass;
    float treble;
    float time;
    float corner;
    vec2 size;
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

float noise(vec2 p)
{
    vec2 cell = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(cell), hash(cell + vec2(1.0, 0.0)), f.x), mix(hash(cell + vec2(0.0, 1.0)), hash(cell + vec2(1.0, 1.0)), f.x), f.y);
}

float stars(vec2 p, float scale)
{
    p *= scale;
    vec2 cell = floor(p);
    float chance = hash(cell);
    vec2 spot = vec2(hash(cell + 3.0), hash(cell + 7.0)) * 0.6 + 0.2;
    float twinkle = 0.75 + 0.25 * sin(time * 1.3 + 40.0 * chance);
    return smoothstep(0.075, 0.0, length(fract(p) - spot)) * step(0.86, chance) * twinkle;
}

// Glowing gas at a distance from the centre (1 is the edge of the shadow) and an angle around it.
// Its streaks turn faster the closer they are; the spectrum lights them from the inside out.
float gas(float r, float angle)
{
    float turn = angle + time * 0.55 / pow(r, 1.5);
    vec2 ring = vec2(cos(turn), sin(turn));
    float streaks = 0.55 * noise(vec2(r * 13.0, 3.0) + ring * 2.2) + 0.45 * noise(vec2(r * 31.0, 9.0) + ring * 4.5);
    float inner = smoothstep(1.35, 1.75, r);
    float outer = 1.0 - smoothstep(2.6, 5.6, r);
    float level = levelAt(clamp((r - 1.4) / 3.9, 0.0, 1.0));
    return inner * outer * outer * (0.30 + 0.9 * streaks) * (0.45 + 1.5 * level) * (2.6 / (0.6 + r));
}

vec3 heat(float value)
{
    vec3 warm = mix(vec3(1.0, 0.45, 0.13), ink.rgb, 0.55);
    return warm * value + vec3(1.0, 0.93, 0.82) * value * value * 0.42;
}

// A black hole after the one on the user's desktop: everything is worked out from flat distances,
// no light rays are traced, so it costs no more than a blurred picture.
void main()
{
    vec2 p = (qt_TexCoord0 - 0.5) * size / size.y;
    p = mat2(0.985, -0.174, 0.174, 0.985) * p;
    float shadow = 0.148 * (1.0 + 0.085 * bass);
    vec2 q = p / shadow;
    float r = length(q);

    // Light from behind is bent around the hole.
    vec2 bent = p * (1.0 - 1.35 * shadow * shadow / max(dot(p, p), 1e-4));
    vec3 color = vec3(0.90, 0.95, 1.0) * (stars(bent + 5.0, 17.0) + 0.6 * stars(bent + 9.0, 33.0)) * smoothstep(1.0, 1.35, r);
    float haze = noise(bent * 2.3 + vec2(time * 0.015, 3.0)) * noise(bent * 4.9 - 7.0);
    color += ink.rgb * haze * 0.16 * smoothstep(1.0, 2.6, r);

    // One side comes towards us and is brighter.
    float beaming = 1.0 - 0.42 * clamp(q.x / 3.4, -1.0, 1.0);

    // The far side of the disc, seen bent over the top and, fainter, under the bottom.
    float angle = atan(q.y, q.x);
    float over = 1.0 + (r - 1.0) * 2.9;
    float top = smoothstep(0.35, -0.55, q.y);
    float arch = gas(max(1.42 + (over - 1.0) * 0.9, 1.0), angle * 0.5 + 1.0) * smoothstep(1.02, 1.10, r) * smoothstep(2.05, 1.12, r);
    color += heat(arch * mix(0.34, 1.25, top) * beaming);

    // The thin ring of light that has gone around the hole.
    float ring = exp(-pow((r - 1.045) / 0.020, 2.0)) + 0.35 * exp(-pow((r - 1.06) / 0.075, 2.0));
    color += mix(vec3(1.0, 0.92, 0.80), ink.rgb, 0.25) * ring * (0.75 + 0.7 * bass) * mix(0.8, 1.15, top) * beaming;
    color *= smoothstep(0.985, 1.015, r);

    // The disc itself, almost edge on: the near half passes in front of the shadow.
    vec2 flat_ = vec2(q.x, q.y / 0.105);
    float rd = length(flat_);
    float front = smoothstep(-0.05, 0.02, q.y);
    float hidden = mix(smoothstep(0.99, 1.04, r), 1.0, front);
    float disc = gas(rd, atan(flat_.y, flat_.x)) * hidden;
    color += heat(disc * beaming * 1.15);
    color += ink.rgb * exp(-abs(q.y) * 3.4) * exp(-abs(q.x) * 0.55) * 0.20 * (0.5 + bass) * smoothstep(0.9, 1.5, r + front);

    color *= 1.0 + 0.22 * bass;
    color = 1.0 - exp(-color * 1.25);
    color += (hash(gl_FragCoord.xy * 0.37) - 0.5) / 255.0;
    fragColor = vec4(max(color, 0.0), 1.0) * insideWindow(qt_TexCoord0, size, corner) * qt_Opacity;
}
