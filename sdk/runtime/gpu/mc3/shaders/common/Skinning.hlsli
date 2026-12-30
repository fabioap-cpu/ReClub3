// Rows are selected through the Xbox address register. A partial set of
// registers can still land on the final row, so clamp each read separately.
float3 skinPosition(float4 position, int row) {
    return float3(dot(position, c[clamp(row, 0, 191)]),
                  dot(position, c[clamp(row + 1, 0, 191)]),
                  dot(position, c[clamp(row + 2, 0, 191)]));
}

float3 skinNormal(float3 normal, int row) {
    return float3(dot(normal, c[clamp(row, 0, 191)].xyz),
                  dot(normal, c[clamp(row + 1, 0, 191)].xyz),
                  dot(normal, c[clamp(row + 2, 0, 191)].xyz));
}
