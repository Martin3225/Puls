#version 440
#extension GL_GOOGLE_include_directive : enable

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float blend; // 0 shows the first picture, 1 the second one
    float pulse;
    float darkness; // 1 for the dark look, 0 for the light one
    vec4 base;
    vec2 size;
    float radius;
    float dim;
    vec4 part; // of the window that is drawn: x, y, width, height
    float fade; // share of the height over which the lower edge disappears
};
layout(binding = 1) uniform sampler2D first;
layout(binding = 2) uniform sampler2D second;

#include "window.glsl"

// Cubic B-spline out of four bilinear reads: a tiny picture turns into perfectly smooth colour.
vec3 soft(sampler2D image, vec2 uv)
{
    const vec2 extent = vec2(64.0, 36.0); // CoverStore::backdrop
    vec2 position = uv * extent - 0.5;
    vec2 cell = floor(position);
    vec2 f = position - cell;
    vec2 g = 1.0 - f;
    vec2 w0 = g * g * g / 6.0;
    vec2 w1 = (4.0 - 6.0 * f * f + 3.0 * f * f * f) / 6.0;
    vec2 w3 = f * f * f / 6.0;
    vec2 w2 = 1.0 - w0 - w1 - w3;
    vec2 low = w0 + w1;
    vec2 high = w2 + w3;
    vec2 a = (cell - 0.5 + w1 / low) / extent;
    vec2 b = (cell + 1.5 + w3 / high) / extent;
    return low.y * (low.x * texture(image, vec2(a.x, a.y)).rgb + high.x * texture(image, vec2(b.x, a.y)).rgb)
        + high.y * (low.x * texture(image, vec2(a.x, b.y)).rgb + high.x * texture(image, vec2(b.x, b.y)).rgb);
}

float noise(vec2 p)
{
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

void main()
{
    vec2 place = part.xy + qt_TexCoord0 * part.zw;
    vec2 uv = (place - 0.5) / (1.0 + 0.09 * pulse) + 0.5;
    vec3 image = mix(soft(first, uv), soft(second, uv), blend);
    float luminance = dot(image, vec3(0.2126, 0.7152, 0.0722));
    image = mix(vec3(luminance), image, 1.25); // blurring dulls the colours

    vec2 centre = (place - vec2(0.5, 0.45)) * vec2(1.0, 0.9);
    float vignette = dot(centre, centre);
    // Bright covers are held back so that white text stays readable, dark ones the other way round.
    vec3 dark = mix(base.rgb, image * (0.62 / (0.62 + 0.75 * luminance)), 0.62) * (1.0 - 0.45 * vignette);
    vec3 light = mix(base.rgb, 0.30 + 0.70 * image, 0.42) + 0.05 * (0.5 - vignette);
    vec3 color = mix(light, dark, darkness) * (1.0 + 0.16 * pulse) * (1.0 - dim);
    color += (noise(gl_FragCoord.xy) - 0.5) / 255.0;
    float edge = fade > 0.0 ? smoothstep(0.0, 1.0, (1.0 - qt_TexCoord0.y) / fade) : 1.0;
    fragColor = vec4(clamp(color, 0.0, 1.0), 1.0) * insideWindow(place, size, radius) * edge * qt_Opacity;
}
