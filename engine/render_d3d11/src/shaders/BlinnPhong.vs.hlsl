// Blinn-Phong 顶点着色器（SM5.0）。
// 构建期由 fxc 编译为 DXBC 并内嵌到二进制（cmake/EmbedShaders.cmake）。
// 列主序常量缓冲与 glm 列主序一致，直接上传字节。

cbuffer CBPerFrame : register(b0) {
    matrix viewProj;
    float4 cameraPos;
    float4 lightDirCount;
    float4 lightColor;
};

cbuffer CBPerLight : register(b1) {
    struct PointLight {
        float4 positionRange;
        float4 colorIntensity;
    };
    PointLight pointLights[8];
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
    float4 clipPos     : SV_POSITION;
    float3 worldNormal : TEXCOORD0;
    float3 worldPos    : TEXCOORD1;
    float2 uv          : TEXCOORD2;
};

VSOutput VS_main(VSInput input) {
    VSOutput out;
    float4 worldPos = mul(float4(input.position, 1.0f), model);
    out.clipPos     = mul(worldPos, viewProj);
    out.worldNormal = mul(float4(input.normal, 0.0f), normalMatrix).xyz;
    out.worldPos    = worldPos.xyz;
    out.uv          = input.uv;
    return out;
}
