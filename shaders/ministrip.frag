#version 440
#extension GL_GOOGLE_include_directive : enable

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float count;
    vec2 size;
    vec4 ink;
    mat4 bands0;
    mat4 bands1;
    mat4 bands2;
    mat4 bands3;
};

#include "spectrum.glsl"

// A row of small bars between the two times under the progress bar.
void main()
{
    vec2 p = qt_TexCoord0 * size;
    float pitch = size.x / count;
    float index = floor(p.x / pitch);
    // Low tones in the middle, high ones at both ends.
    float from = abs((index + 0.5) / count * 2.0 - 1.0);
    float level = levelAt(from * 0.92 + 0.02);
    float width = min(3.0, pitch * 0.55);
    float halfHeight = 0.5 * width + level * (size.y - width) * 0.5;
    vec2 q = abs(vec2(p.x - (index + 0.5) * pitch, p.y - size.y * 0.5));
    float distance = length(vec2(q.x, max(0.0, q.y - halfHeight + 0.5 * width))) - 0.5 * width;
    float alpha = clamp(0.5 - distance / fwidth(p.y), 0.0, 1.0) * (0.35 + 0.65 * level);
    fragColor = vec4(ink.rgb, 1.0) * ink.a * alpha * qt_Opacity;
}
