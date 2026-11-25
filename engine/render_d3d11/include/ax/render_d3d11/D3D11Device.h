#pragma once

#include "ax/core/Result.h"
#include "ax/render/IRenderDevice.h"
#include "ax/render/RenderTypes.h"

#include <memory>

namespace ax::render_d3d11 {

// 工厂函数：创建 D3D11 实现的 IRenderDevice
AX_NODISCARD Result<std::unique_ptr<ax::render::IRenderDevice>> CreateD3D11RenderDevice(
    const ax::render::RenderDeviceDesc& desc);

} // namespace ax::render_d3d11
