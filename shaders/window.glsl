// How much of a pixel lies inside a window with round corners: 1 inside, 0 beyond them.
float insideWindow(vec2 position, vec2 size, float corner)
{
    vec2 q = abs(position * size - 0.5 * size) - 0.5 * size + corner;
    float outside = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - corner;
    float pixel = fwidth(outside);
    return corner > 0.0 ? clamp(0.5 - outside / pixel, 0.0, 1.0) : 1.0;
}
