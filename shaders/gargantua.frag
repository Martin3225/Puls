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

#include "hash.glsl"
#include "spectrum.glsl"
#include "window.glsl"

const float kTurn = 6.2831853;
const float kInner = 0.8; // edges of the disc; 1 is the edge of the shadow
const float kOuter = 6.6;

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
    return (1.0 - smoothstep(0.0, 0.075, length(fract(p) - spot))) * step(0.86, chance) * twinkle;
}

// One ring of gas: uneven brightness along it, turning as a whole, faster the closer it is. The
// number of its pieces is whole, so that nothing shows where the angle starts again.
float ring(float index, float around, float density, float pieces)
{
    float r = max(index / density, 0.8);
    float place = fract(around + time * 0.0875 / (r * sqrt(r)) + hash(vec2(index, pieces))) * pieces;
    float piece = floor(place);
    float part = place - piece;
    part = part * part * (3.0 - 2.0 * part);
    return mix(hash(vec2(piece, index)), hash(vec2(piece + 1.0 < pieces ? piece + 1.0 : 0.0, index)), part);
}

// Rings next to each other. Where they are too narrow for the pixels, only their average is left.
float rings(float r, float pixel, float around, float density, float pieces)
{
    float index = floor(r * density);
    float part = r * density - index;
    part = part * part * (3.0 - 2.0 * part);
    float value = mix(ring(index, around, density, pieces), ring(index + 1.0, around, density, pieces), part);
    return mix(value, 0.5, smoothstep(0.35, 0.9, pixel * density));
}

// Glowing gas of the disc at a distance from the centre (1 is the edge of the shadow) and an angle
// around it. The spectrum lights it from the inside out.
float gas(float r, float pixel, float angle)
{
    if (r < kInner || r > kOuter)
        return 0.0;
    float around = angle / kTurn;
    float streaks = 0.5 * rings(r, pixel, around, 7.0, 7.0) + 0.5 * rings(r, pixel, around, 22.0, 17.0);
    float inner = smoothstep(kInner, 1.45, r);
    float outer = 1.0 - smoothstep(2.0, kOuter, r);
    float level = levelAt((r - 1.2) / 4.2);
    return inner * outer * outer * (0.14 + 1.3 * streaks * streaks) * (0.45 + 1.5 * level) * (3.0 / (0.4 + r));
}

// White close to the hole, in the colour of the cover farther out.
vec3 heat(float value, float r)
{
    float hot = 1.0 - smoothstep(1.0, 3.2, r);
    vec3 warm = mix(mix(vec3(1.0, 0.45, 0.13), ink.rgb, 0.6), vec3(1.0, 0.90, 0.80), 0.6 * hot);
    return warm * value + vec3(1.0, 0.93, 0.85) * value * value * (0.16 + 0.30 * hot);
}

// The spectrum as plain bars along the bottom of the window. Low tones are at both ends, so that
// the tall bars stand beside the hole and not behind it.
float bars()
{
    float count = floor(23.0 * size.x / size.y); // in one half
    float place = (1.0 - abs(2.0 * qt_TexCoord0.x - 1.0)) * count;
    float index = min(floor(place), count - 1.0);
    float height = 1.0 - qt_TexCoord0.y;
    float level = 0.52 * levelAt((index + 0.5) / count);
    float across = clamp((0.36 - abs(place - index - 0.5)) / fwidth(place) + 0.5, 0.0, 1.0);
    float up = clamp((level - height) / fwidth(height), 0.0, 1.0);
    return across * up * (0.45 + 1.05 * height);
}

// A black hole after the one on the user's desktop. No light rays are traced: where a ray meets the
// disc follows from a formula, so it costs no more than a blurred picture.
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
    float bar = bars();
    color = color * (1.0 - 0.6 * bar) + ink.rgb * bar * 0.40;

    // Where the ray of this pixel meets the disc, seen almost from its edge. The near half passes in
    // front of the shadow, the far half is lifted over it by gravity (Beloborodov's approximation).
    vec2 plane = vec2(q.x, q.y / 0.105);
    float across = max(length(plane), 1e-3);
    float angle = atan(plane.y, plane.x);
    float nearness = 0.9945 * plane.y / across; // 1 in front of the hole, -1 behind it
    float lift = 0.1925 * (1.0 - nearness) / (1.0 + nearness);
    float first = sqrt(lift * lift + across * across) - lift;
    // Light that went around the hole shows the disc once more, from below. Exact paths would squeeze
    // it towards the hole at both ends, which looks like a kink, so these are plain circles.
    float turned = max(r - 1.0, 0.0);
    float second = 0.7 + turned * (1.64 + 2.4 * turned);

    // One side comes towards us and is brighter.
    float beaming = 1.0 - 0.38 * clamp(q.x / 3.4, -1.0, 1.0);

    // The circles end under the near half of the disc.
    float below = gas(second, fwidth(second), angle + 0.5 * kTurn) * 0.55 * smoothstep(2.0, 5.0, first);
    color = color * exp(-1.6 * below) + heat(below * beaming, second);

    // The thin ring of light that has gone around the hole.
    vec2 away = (r - vec2(1.022, 1.03)) / vec2(0.012, 0.06);
    vec2 halo = exp(-away * away);
    color += mix(vec3(1.0, 0.92, 0.80), ink.rgb, 0.25) * (halo.x + 0.22 * halo.y) * (0.75 + 0.7 * bass) * beaming;
    float outside = smoothstep(0.985, 1.015, r);
    color *= outside;

    float disc = gas(first, fwidth(first), angle) * max(outside, smoothstep(0.0, 0.03, q.y));
    color = color * exp(-1.6 * disc) + heat(disc * beaming * (1.05 - 0.2 * nearness), first + 0.8 + 0.8 * nearness);

    // Light gathers where the far half rises over the hole.
    float open = max(outside, smoothstep(0.05, 0.30, q.y));
    float foot = length(vec2(abs(q.x) - 1.45, q.y) * vec2(0.75, 1.9));
    color += mix(vec3(1.0, 0.92, 0.82), ink.rgb, 0.35) * exp(-2.1 * foot) * (0.35 + 0.9 * bass) * beaming * open;
    color += ink.rgb * exp(-abs(q.y) * 2.2 - abs(q.x) * 0.5) * 0.16 * (0.5 + bass) * open;

    color *= 1.0 + 0.22 * bass;
    color = 1.0 - exp(-color * 1.25);
    color += (hash(gl_FragCoord.xy * 0.37) - 0.5) / 255.0;
    fragColor = vec4(max(color, 0.0), 1.0) * insideWindow(qt_TexCoord0, size, corner) * qt_Opacity;
}
