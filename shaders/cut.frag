#version 440
#extension GL_GOOGLE_include_directive : enable

// Whatever has no round corners of its own, cut to those of the window.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float corner;
    vec2 size;
};
layout(binding = 1) uniform sampler2D source;

#include "window.glsl"

void main()
{
    fragColor = texture(source, qt_TexCoord0) * insideWindow(qt_TexCoord0, size, corner) * qt_Opacity;
}
