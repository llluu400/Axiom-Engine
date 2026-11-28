// 选中描边顶点着色器（扩张法 / inverted hull，SM5.0）。
// 沿法线外扩后只画背面，作为主渲染之后的第二个 pass。

cbuffer CBPerFrame : register(b0) {
    matrix viewProj;
    float4 cameraPos;
    float4 lightDirCount;
    float4 lightColor;
};

cbuffer CBPerObject : register(b2) {
    matrix model;
    matrix normalMatrix;
    float4 albedo;
    float4 materialParams;
};

struct VSInput {
    float3 position : POSITION;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
};

struct VSOutput {
    float4 clipPos : SV_POSITION;
};

VSOutput VS_main(VSInput input) {
    VSOutput out;
    float3 expanded = input.position + normalize(input.normal) * 0.035f;
    out.clipPos = mul(mul(float4(expanded, 1.0f), model), viewProj);
    return out;
}
