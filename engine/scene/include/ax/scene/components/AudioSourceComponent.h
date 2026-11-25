#pragma once

#include "ax/core/Types.h"

namespace ax::scene {

// 音频源组件（M5 仅承载资源引用与 Inspector 槽；实际播放由 M7 音频系统接管）。
struct AudioSourceComponent {
    ax::AssetId clip = 0;
    bool        playOnStart = false;
    bool        loop        = false;
    float       volume      = 1.0f;
    float       pitch       = 1.0f;
    bool        spatialized = false;
    float       minDistance = 1.0f;
    float       maxDistance = 20.0f;
};

// 音频监听者（可选）。存在多个时音频系统使用第一个；否则用 primary Camera。
struct AudioListenerComponent {
    bool enabled = true;
};

} // namespace ax::scene
