#pragma once

#include "stringra/core/Types.h"
#include "stringra/math/Math.h"
#include "stringra/render/Handles.h"

#include <string>

namespace stringra::render {

// 前置声明：Mesh 定义在 stringra/render/Mesh.h，Material 不需要完整定义
struct Mesh;

// 点光源：位置、颜色、强度、影响范围
struct PointLight {
    glm::vec3 position{0.0f};
    glm::vec3 color{1.0f};   // RGB
    float     intensity = 1.0f;
    float     range     = 20.0f;
};

// 方向光：方向（世界空间，必须归一化）、颜色、强度
struct DirectionalLight {
    glm::vec3 direction{0.0f, -1.0f, 0.0f};  // 默认向下
    glm::vec3 color{1.0f};
    float     intensity = 1.0f;
};

// 材质 POD：Blinn-Phong 参数
struct Material {
    glm::vec3 albedo{0.8f};       // 漫反射色
    float     metallic  = 0.0f;   // 金属度（0 = 电介质，1 = 金属）
    float     smoothness = 0.5f;  // 粗糙度反向（1 = 完全光滑）

    // 可选纹理（0 表示不用）
    TextureHandle albedoTexture   = kInvalidTexture;
    TextureHandle normalTexture   = kInvalidTexture;
    TextureHandle metallicTexture = kInvalidTexture;

    // 纹理来源资源 ID（仅编辑器用于显示/重新加载；0 = 无）。
    stringra::AssetId albedoTextureAsset = 0;

    std::string debugName;
};

// 场景中的一个 draw call：mesh + transform + material
struct DrawCall {
    Mesh*     mesh     = nullptr;
    Material* material = nullptr;
    glm::mat4 worldMatrix{1.0f};
    glm::mat4 normalMatrix{1.0f};
};

} // namespace stringra::render
