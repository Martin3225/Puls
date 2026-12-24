// The 64 levels of Visualizer. Every shader that includes this has bands0 to bands3 in its uniforms.
float bandAt(int wanted)
{
    int index = wanted < 0 ? 0 : wanted > 63 ? 63 : wanted;
    int part = index / 16;
    int column = (index - part * 16) / 4;
    int row = index - (index / 4) * 4;
    if (part == 0)
        return bands0[column][row];
    if (part == 1)
        return bands1[column][row];
    if (part == 2)
        return bands2[column][row];
    return bands3[column][row];
}

float levelAt(float position) // 0 the lowest tones, 1 the highest
{
    float index = clamp(position, 0.0, 1.0) * 63.0;
    float part = fract(index);
    part = part * part * (3.0 - 2.0 * part);
    return mix(bandAt(int(index)), bandAt(int(index) + 1), part);
}
