#pragma once

#include "stringra/core/Result.h"
#include "stringra/render/IRenderDevice.h"
#include "stringra/render/RenderTypes.h"

#include <memory>

namespace stringra::render_d3d11 {

// 工厂函数：创建 D3D11 实现的 IRenderDevice
STRINGRA_NODISCARD Result<std::unique_ptr<stringra::render::IRenderDevice>> CreateD3D11RenderDevice(
    const stringra::render::RenderDeviceDesc& desc);

} // namespace stringra::render_d3d11
