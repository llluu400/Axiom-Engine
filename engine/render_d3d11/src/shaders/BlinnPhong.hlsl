// Blinn-Phong HLSL —— SM5.0
// 列主序常量缓冲（与 glm 列主序一致，直接上传字节）。
// slot 0 = CBPerFrame, slot 1 = CBPerLight, slot 2 = CBPerObject.
// VS 输出: SV_POSITION + 世界空间法线/位置（PS 用来做光照计算）。

#ifndef __cplusplus

cbuffer CBPerFrame : register(b0) {
    matrix viewProj;         // row -major 上传：glm 列主序 → HLSL 列主序直接对齐
    float4 cameraPos;        // w unused
    float4 lightDirCount;    // xyz=平行光方向(已归一化), w=点光数量
    float4 lightColor;       // rgb=平行光颜色*强度, a unused
};

cbuffer CBPerLight : register(b1) {
    struct PointLight {
        float4 positionRange;   // xyz=位置, w=范围
        float4 colorIntensity;  // rgb=颜色*强度, a unused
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

// 顶点着色器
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

// ---------- Vertex Shader ----------
VSOutput VS_main(VSInput input) {
    VSOutput out;
    float4 worldPos = mul(float4(input.position, 1.0f), model);
    out.clipPos     = mul(worldPos, viewProj);
    out.worldNormal = mul(float4(input.normal, 0.0f), normalMatrix).xyz;
    out.worldPos    = worldPos.xyz;
    out.uv          = input.uv;
    return out;
}

// ---------- Pixel Shader ----------
float4 PS_main(VSOutput input) : SV_Target {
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

    // 平行光
    float3 diffuse = max(dot(N, L), 0.0f) * lightColor.rgb;
    float3 halfVec = normalize(L + V);
    float  spec    = pow(max(dot(N, halfVec), 0.0f), specPower);
    float3 lightContrib = diffuse * 0.6f + spec * specTint * lightColor.rgb * 0.4f;

    // 点光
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

        // 距离衰减（线性 + 二次）
        float attenuation = 1.0f - dist / R;
        attenuation = attenuation * attenuation;

        float3 plDiffuse = max(dot(N, Ldir), 0.0f) * plColor * attenuation;
        float3 plHalf    = normalize(Ldir + V);
        float  plSpec    = pow(max(dot(N, plHalf), 0.0f), specPower);
        lightContrib += (plDiffuse * 0.6f + plSpec * plColor * specTint * 0.4f) * plIntensity;
    }

    // 环境光（简化）
    float3 ambient = float3(0.15f, 0.17f, 0.20f);

    float3 color = surfaceAlbedo * (ambient + lightContrib);

    // 简单 gamma 校正
    color = pow(color, float3(1.0f / 2.2f));

    return float4(color, 1.0f);
}

#endif // !__cplusplus

// ---------- C++ 侧嵌入 HLSL 源码 ----------
#ifdef __cplusplus
namespace stringra::render_d3d11::shaders {

// VS 源码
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
    float4 albedo;          // rgb = 漫反射色, a = metallic
    float4 materialParams;  // x = smoothness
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

// PS 源码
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
    float4 materialParams;  // x = smoothness
};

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

} // namespace stringra::render_d3d11::shaders
#endif // __cplusplus
