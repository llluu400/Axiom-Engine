#pragma once

#include "stringra/math/Math.h"

namespace stringra::scene {

// 方向光：无限远，方向代表光的入射方向（世界空间），不归一化也行，内部会 normalize。
struct DirectionalLightComponent {
    glm::vec3 direction{0.0f, -1.0f, 0.0f};
    glm::vec3 color{1.0f};
    float     intensity = 1.0f;
};

// 点光：从点向四周发散，有范围。
struct PointLightComponent {
    glm::vec3 color{1.0f};
    float     intensity = 1.0f;
    float     range     = 20.0f;
};

} // namespace stringra::scene
