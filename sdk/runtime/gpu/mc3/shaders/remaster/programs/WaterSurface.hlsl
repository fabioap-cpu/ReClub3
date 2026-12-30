// The existing water mesh establishes coverage and depth. Its old
// animated bump sequence is replaced by the continuous wave field.
MaterialInputs mcReadSurface(VOut i, float3 highlight) {
    MaterialInputs water = (MaterialInputs)0;
    water.t0 = float4(.075,.177,.206,1);
    water.colour = water.t0.rgb;
    water.opacity = 1;
    return water;
}
