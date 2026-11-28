// 选中描边像素着色器（固定颜色，SM5.0）。

struct PSInput {
    float4 clipPos : SV_POSITION;
};

float4 PS_main(PSInput input) : SV_Target {
    return float4(1.0f, 0.55f, 0.15f, 1.0f);
}
