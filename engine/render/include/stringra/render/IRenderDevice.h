#pragma once

#include "stringra/core/Result.h"
#include "stringra/render/Handles.h"
#include "stringra/render/RenderTypes.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace stringra::render {

// ---------------------------------------------------------------
// IRenderDevice：纯虚接口，由后端实现。
// 不变量：
//   - 公共头零 D3D 类型（P-03）
//   - 渲染状态只在 SetPipeline() 中整体设置，Draw 函数不隐式改状态
//   - 每帧从 BeginFrame() 的干净状态开始
// ---------------------------------------------------------------
class IRenderDevice {
public:
    virtual ~IRenderDevice() = default;

    // 后端名称（"D3D11" / "Null"）
    [[nodiscard]] virtual std::string_view GetBackendName() const = 0;

    // 返回是否为 WARP / 软光栅
    [[nodiscard]] virtual bool IsWarp() const = 0;

    // -----------------------------------------------------------
    // 资源创建
    // -----------------------------------------------------------
    virtual Result<BufferHandle> CreateBuffer(
        const BufferDesc& desc,
        const void* initialData = nullptr) = 0;

    virtual Result<TextureHandle> CreateTexture2D(
        const TextureDesc& desc,
        const void* initialData = nullptr,
        std::size_t initialRowPitch = 0) = 0;

    virtual Result<SamplerHandle> CreateSampler(
        const SamplerDesc& desc) = 0;

    virtual Result<PipelineHandle> CreatePipeline(
        const PipelineDesc& desc) = 0;

    // 离屏渲染目标：调用方先创建 color（RGBA8，renderTarget=true）与 depth
    // （DepthStencil）纹理，再组合为 RT。后端持有引用，纹理生命周期由调用方管理。
    virtual Result<RenderTargetHandle> CreateRenderTarget(
        TextureHandle colorTexture,
        TextureHandle depthTexture,
        std::string_view debugName = {}) = 0;

    // 释放资源（后端在内部回收）
    virtual void DestroyBuffer(BufferHandle handle) = 0;
    virtual void DestroyTexture(TextureHandle handle) = 0;
    virtual void DestroySampler(SamplerHandle handle) = 0;
    virtual void DestroyPipeline(PipelineHandle handle) = 0;
    virtual void DestroyRenderTarget(RenderTargetHandle handle) = 0;

    // -----------------------------------------------------------
    // 帧控制
    // -----------------------------------------------------------
    virtual void BeginFrame() = 0;
    virtual void EndFrame()   = 0;
    virtual void Present()    = 0;

    // 切换渲染目标。BeginFrame 默认绑定 backbuffer；
    // 编辑器视口在场景渲染前 BindRenderTarget(rt)，之后必须 BindBackbuffer() 恢复。
    virtual void BindRenderTarget(RenderTargetHandle rt) = 0;
    virtual void BindBackbuffer() = 0;

    // 调整 backbuffer 大小（窗口 resize 时调用）
    virtual Result<void> Resize(std::uint32_t width, std::uint32_t height) = 0;

    // -----------------------------------------------------------
    // 命令提交（MVP immediate context，单线程）
    // 约定：调用顺序 = 渲染管线顺序；SetPipeline 整体设置 PSO，
    // 后续 SetVertexBuffer/SetIndexBuffer/SetConstantBuffer/Draw 不再改状态。
    // -----------------------------------------------------------
    virtual void SetPipeline(PipelineHandle pipeline) = 0;

    virtual void SetViewport(
        float x, float y, float width, float height,
        float minZ = 0.0f, float maxZ = 1.0f) = 0;

    virtual void SetScissor(
        std::int32_t left, std::int32_t top,
        std::int32_t right, std::int32_t bottom) = 0;

    virtual void SetVertexBuffer(
        BufferHandle buffer, std::size_t offset = 0) = 0;

    virtual void SetIndexBuffer(
        BufferHandle buffer, std::size_t offset = 0,
        IndexFormat format = IndexFormat::UInt32) = 0;

    virtual void SetConstantBuffer(
        std::uint32_t slot, BufferHandle buffer) = 0;

    virtual void SetShaderResource(
        std::uint32_t slot, TextureHandle texture) = 0;

    virtual void SetSampler(
        std::uint32_t slot, SamplerHandle sampler) = 0;

    virtual void ClearBackbuffer(
        float r, float g, float b, float a = 1.0f,
        float depth = 1.0f) = 0;

    virtual void Draw(std::uint32_t vertexCount, std::uint32_t firstVertex = 0) = 0;

    virtual void DrawIndexed(
        std::uint32_t indexCount,
        std::uint32_t firstIndex = 0,
        std::int32_t  vertexOffset = 0) = 0;

    // -----------------------------------------------------------
    // 调试
    // -----------------------------------------------------------
    virtual void SetBufferDebugName(BufferHandle handle, std::string_view name) = 0;
    virtual void SetTextureDebugName(TextureHandle handle, std::string_view name) = 0;

    // -----------------------------------------------------------
    // 像素读回（测试/工具用）
    // 读取离屏渲染目标颜色缓冲的指定像素（RGBA8，左上角为原点）。
    // 会阻塞等待 GPU（staging copy + Map），禁止在每帧循环里调用。
    // -----------------------------------------------------------
    virtual Result<PixelColor> ReadRenderTargetPixel(
        RenderTargetHandle rt, std::uint32_t x, std::uint32_t y) = 0;

    // -----------------------------------------------------------
    // 编辑器专用逃生口
    // 返回后端原生着色器资源视图（D3D11: ID3D11ShaderResourceView*），
    // 仅供 apps/editor 把它交给 ImGui DX11 后端显示视口。其他模块禁止使用（P-03）。
    // -----------------------------------------------------------
    virtual void* GetNativeTextureView(TextureHandle handle) = 0;

    // 原生设备/即时上下文（D3D11: ID3D11Device* / ID3D11DeviceContext*），
    // 仅供 apps/editor 初始化 ImGui DX11 后端使用。
    virtual void* GetNativeDevice() = 0;
    virtual void* GetNativeContext() = 0;
};

} // namespace stringra::render
