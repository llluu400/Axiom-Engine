#pragma once

#include "stringra/core/Types.h"
#include "stringra/math/Math.h"
#include "stringra/render/Camera.h"
#include "stringra/render/Mesh.h"
#include "stringra/scene/World.h"

#include <functional>
#include <optional>
#include <vector>

namespace stringra::editor {

// 世界空间射线。direction 必须归一化。
struct PickRay {
    glm::vec3 origin{0.0f};
    glm::vec3 direction{0.0f, 0.0f, -1.0f};
};

// 实体世界矩阵（沿父链拼接 T * R * S）。
[[nodiscard]] glm::mat4 ComputeEntityWorldMatrix(stringra::scene::World& world,
                                                 const stringra::scene::Entity& entity);

// 屏幕像素坐标（左上原点，y 向下）→ 世界空间射线。
[[nodiscard]] PickRay MakePickRay(const stringra::render::Camera& camera,
                                  float aspectWidthOverHeight,
                                  float screenX, float screenY,
                                  float screenWidth, float screenHeight);

// 网格查询回调；返回 nullptr 表示该资产无 CPU 网格，跳过拾取。
using PickMeshLookup = std::function<const stringra::render::Mesh*(stringra::EntityId)>;

struct PickHit {
    stringra::EntityId entity   = stringra::kInvalidEntityId;
    float        distance = 0.0f;   // 沿射线的世界空间距离
};

// CPU 三角形拾取：每个网格实体把射线变换到局部空间后与三角形求交，
// 返回最近命中；没有命中的实体返回 std::nullopt。
[[nodiscard]] std::optional<PickHit> PickEntity(
    stringra::scene::World& world, const PickRay& ray,
    const PickMeshLookup& lookup, float maxDistance = 1e9f);

// 屏幕矩形框选：实体局部包围盒 8 顶点投影到屏幕，任一顶点落入矩形即入选。
// 只处理带网格的实体，结果按世界遍历顺序稳定输出。
[[nodiscard]] std::vector<stringra::EntityId> PickEntitiesInScreenRect(
    stringra::scene::World& world, const stringra::render::Camera& camera,
    float aspectWidthOverHeight,
    float minX, float minY, float maxX, float maxY,
    float screenWidth, float screenHeight,
    const PickMeshLookup& lookup);

// ---------------------------------------------------------------------------
// M5-2：换父保持世界变换
// ---------------------------------------------------------------------------

// 返回 child 挂到 newParent 后应写入的局部矩阵：inverse(newParentWorld) * childWorld。
// 挂到根节点时传入单位矩阵。
[[nodiscard]] glm::mat4 ComputeLocalMatrixUnderParent(const glm::mat4& childWorld,
                                                      const glm::mat4& newParentWorld);

// 局部矩阵分解回 TRS（忽略剪切/透视）。奇异矩阵（如零缩放）返回 false。
[[nodiscard]] bool DecomposeTRS(const glm::mat4& local,
                                glm::vec3& outPosition,
                                glm::quat& outRotation,
                                glm::vec3& outScale);

} // namespace stringra::editor
