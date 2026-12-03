#pragma once

// 全局数学约定（任何改动必须同步 docs/02-architecture.md 第 6 节）：
//  - 右手系，+Y 向上，相机局部前方 -Z
//  - 深度范围 0..1（D3D 约定）
//  - 矩阵列主序（glm 原生），只有 D3D11 后端负责上传时转置
#define GLM_FORCE_RADIANS
#define GLM_FORCE_DEPTH_ZERO_TO_ONE

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace stringra {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kDegToRad = kPi / 180.0f;
inline constexpr float kRadToDeg = 180.0f / kPi;

[[nodiscard]] inline float ToRadians(float degrees) noexcept { return degrees * kDegToRad; }
[[nodiscard]] inline float ToDegrees(float radians) noexcept { return radians * kRadToDeg; }

} // namespace stringra
