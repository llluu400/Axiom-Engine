#pragma once

// Blinn-Phong HLSL 源码（SM5.0），C++ 侧用原始字符串字面量内嵌。
// 编译时由 D3D11 后端实时调用 D3DCompile，首次编译后缓存字节码到磁盘。

namespace stringra::render_d3d11::shaders {

// ---------------------------------------------------------------
// Vertex Shader: 标准 StandardVertex 布局 → clip pos + 世界空间属性
// ---------------------------------------------------------------
inline constexpr const char* kBlinnPhongVS = R"(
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
    float4 clipPos   : SV_POSITION;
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
)";

// ---------------------------------------------------------------
// Pixel Shader: Blinn-Phong 光照（1 平行光 + 最多 8 点光）
// ---------------------------------------------------------------
inline constexpr const char* kBlinnPhongPS = R"(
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
    float4 albedo;          // rgb = 漫反射色, a = metallic
    float4 materialParams;  // x = smoothness, y = 是否使用 albedo 纹理
};

Texture2D    albedoMap     : register(t0);
SamplerState albedoSampler : register(s0);

struct VSInput {
    float4 clipPos   : SV_POSITION;
    float3 worldNormal : TEXCOORD0;
    float3 worldPos    : TEXCOORD1;
    float2 uv          : TEXCOORD2;
};

float4 PS_main(VSInput input) : SV_Target {
    float3 N = normalize(input.worldNormal);
    float3 V = normalize(cameraPos.xyz - input.worldPos);
    float3 L = normalize(lightDirCount.xyz);

    float3 surfaceAlbedo = albedo.rgb;
    if (materialParams.y > 0.5f) {
        surfaceAlbedo = albedo.rgb * albedoMap.Sample(albedoSampler, input.uv).rgb;
    }
    float  specPower     = 4.0f + materialParams.x * 124.0f;  // smoothness → [4, 128]
    // 金属的镜面反射被 albedo 染色，电介质保持中性高光
    float3 specTint      = lerp(float3(0.04f, 0.04f, 0.04f), surfaceAlbedo, albedo.a);

    float3 diffuse = max(dot(N, L), 0.0f) * lightColor.rgb;
    float3 halfVec = normalize(L + V);
    float  spec    = pow(max(dot(N, halfVec), 0.0f), specPower);
    float3 lightContrib = diffuse * 0.6f + spec * specTint * lightColor.rgb * 0.4f;

    int numPointLights = (int)lightDirCount.w;
    for (int i = 0; i < numPointLights; ++i) {
        float3 P = pointLights[i].positionRange.xyz;
        float  R = pointLights[i].positionRange.w;
        float3 plColor = pointLights[i].colorIntensity.rgb;
        float  plIntensity = pointLights[i].colorIntensity.w;

        float3 toL = P - input.worldPos;
        float  dist = length(toL);
        if (dist >= R) continue;
        float3 Ldir = toL / dist;

        float attenuation = 1.0f - dist / R;
        attenuation = attenuation * attenuation;

        float3 plDiffuse = max(dot(N, Ldir), 0.0f) * plColor * attenuation;
        float3 plHalf    = normalize(Ldir + V);
        float  plSpec    = pow(max(dot(N, plHalf), 0.0f), specPower);
        lightContrib += (plDiffuse * 0.6f + plSpec * plColor * specTint * 0.4f) * plIntensity;
    }

    float3 ambient = float3(0.15f, 0.17f, 0.20f);
    float3 color   = surfaceAlbedo * (ambient + lightContrib);
    color = pow(color, float3(1.0f / 2.2f));

    return float4(color, 1.0f);
}
)";

// ---------------------------------------------------------------
// 选中描边（扩张法 / inverted hull）：沿法线外扩后只画背面，
// 在主渲染 pass 之后作为第二个 pass 提交，不影响主路径。
// ---------------------------------------------------------------
inline constexpr const char* kOutlineVS = R"(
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
)";

inline constexpr const char* kOutlinePS = R"(
struct VSInput {
    float4 clipPos : SV_POSITION;
};

float4 PS_main(VSInput input) : SV_Target {
    return float4(1.0f, 0.55f, 0.15f, 1.0f);
}
)";

} // namespace stringra::render_d3d11::shaders
