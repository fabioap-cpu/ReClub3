struct Projector {
    float4 row0;
    float4 row1;
    float4 row2;
    float4 row3;
    float4 reconstruction;
};

struct Headlamp {
    float4 centreRange;
    float4 axisWidth;
    float4 tintHeight;
    float4 spillRange;
    float4 shape;
};

Texture2D<float> shadowAtlas : register(t4);
