
struct VSInput {
    float4 clipPos : SV_POSITION;
};

float4 PS_main(VSInput input) : SV_Target {
    return float4(1.0f, 0.55f, 0.15f, 1.0f);
}
