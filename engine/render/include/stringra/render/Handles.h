#pragma once

#include <cstdint>

namespace stringra::render {

// 渲染资源句柄：64 位 POD，0 表示无效。具体类型由后端实现。
using BufferHandle   = std::uint64_t;
using TextureHandle  = std::uint64_t;
using SamplerHandle  = std::uint64_t;
using PipelineHandle = std::uint64_t;
using FenceHandle    = std::uint64_t;
// 离屏渲染目标：由 color + depth 两张纹理组合而成（M4 编辑器视口用）
using RenderTargetHandle = std::uint64_t;

inline constexpr BufferHandle   kInvalidBuffer   = 0;
inline constexpr TextureHandle  kInvalidTexture  = 0;
inline constexpr SamplerHandle  kInvalidSampler  = 0;
inline constexpr PipelineHandle kInvalidPipeline = 0;
inline constexpr FenceHandle    kInvalidFence    = 0;
inline constexpr RenderTargetHandle kInvalidRenderTarget = 0;

} // namespace stringra::render
