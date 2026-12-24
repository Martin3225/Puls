// A number from 0 to 1 that looks like chance but is always the same for the same place.
float hash(vec2 place)
{
    uvec2 bits = floatBitsToUint(place + 0.0); // turns -0 into 0
    uint mixed = bits.x * 2654435769u + (bits.y ^ (bits.y >> 15)) * 1540483477u;
    mixed = (mixed ^ (mixed >> 16)) * 73244475u;
    mixed = (mixed ^ (mixed >> 13)) * 73244475u;
    return float((mixed ^ (mixed >> 16)) >> 8) / 16777216.0;
}
