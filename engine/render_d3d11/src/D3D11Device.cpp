#include "stringra/core/Log.h"
#include "stringra/core/Path.h"
#include "stringra/render/IRenderDevice.h"
#include "stringra/render/RenderTypes.h"
#include "stringra/render_d3d11/D3D11Device.h"
#include "stringra/render_d3d11/D3D11ShaderCompiler.h"
#include "stringra/render_d3d11/D3D11Utils.h"

#include <d3d11.h>
#include <dxgi.h>
#include <dxgidebug.h>
#include <windows.h>

#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace stringra::render_d3d11 {

// ===============================================================
// 内部辅助
// ===============================================================

namespace {

template <typename T>
T* NextHandle() {
    static std::atomic<std::uint64_t> counter{1};
    return reinterpret_cast<T*>(static_cast<std::uintptr_t>(counter.fetch_add(1)));
}

// 把 stringra::PrimitiveTopology 映射到 D3D11_PRIMITIVE_TOPOLOGY
D3D11_PRIMITIVE_TOPOLOGY ToD3DTopology(stringra::render::PrimitiveTopology t) {
    switch (t) {
    case stringra::render::PrimitiveTopology::PointList:     return D3D11_PRIMITIVE_TOPOLOGY_POINTLIST;
    case stringra::render::PrimitiveTopology::LineList:      return D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
    case stringra::render::PrimitiveTopology::LineStrip:     return D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP;
    case stringra::render::PrimitiveTopology::TriangleList:  return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    case stringra::render::PrimitiveTopology::TriangleStrip: return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
    }
    return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
}

DXGI_FORMAT ToDXGIFormat(stringra::render::TextureFormat f) {
    switch (f) {
    case stringra::render::TextureFormat::RGBA8:        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case stringra::render::TextureFormat::R32Float:     return DXGI_FORMAT_R32_FLOAT;
    case stringra::render::TextureFormat::DepthStencil:  return DXGI_FORMAT_D24_UNORM_S8_UINT;
    case stringra::render::TextureFormat::Unknown:       return DXGI_FORMAT_UNKNOWN;
    }
    return DXGI_FORMAT_UNKNOWN;
}

D3D11_CULL_MODE ToD3DCullMode(stringra::render::CullMode m) {
    switch (m) {
    case stringra::render::CullMode::None:  return D3D11_CULL_NONE;
    case stringra::render::CullMode::Front: return D3D11_CULL_FRONT;
    case stringra::render::CullMode::Back:  return D3D11_CULL_BACK;
    }
    return D3D11_CULL_BACK;
}

D3D11_FILL_MODE ToD3DFillMode(stringra::render::FillMode m) {
    switch (m) {
    case stringra::render::FillMode::Solid:     return D3D11_FILL_SOLID;
    case stringra::render::FillMode::Wireframe: return D3D11_FILL_WIREFRAME;
    }
    return D3D11_FILL_SOLID;
}

D3D11_COMPARISON_FUNC ToD3DCompare(stringra::render::DepthCompare c) {
    switch (c) {
    case stringra::render::DepthCompare::Never:        return D3D11_COMPARISON_NEVER;
    case stringra::render::DepthCompare::Less:         return D3D11_COMPARISON_LESS;
    case stringra::render::DepthCompare::Equal:        return D3D11_COMPARISON_EQUAL;
    case stringra::render::DepthCompare::LessEqual:    return D3D11_COMPARISON_LESS_EQUAL;
    case stringra::render::DepthCompare::Greater:      return D3D11_COMPARISON_GREATER;
    case stringra::render::DepthCompare::NotEqual:     return D3D11_COMPARISON_NOT_EQUAL;
    case stringra::render::DepthCompare::GreaterEqual: return D3D11_COMPARISON_GREATER_EQUAL;
    case stringra::render::DepthCompare::Always:       return D3D11_COMPARISON_ALWAYS;
    }
    return D3D11_COMPARISON_LESS;
}

} // namespace

// ===============================================================
// Pipeline 状态（一个 D3D11 pipeline object = VS + PS + InputLayout
// + RasterizerState + DepthStencilState + BlendState）
// ===============================================================

struct PipelineState {
    Microsoft::WRL::ComPtr<ID3D11VertexShader>     vs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>      ps;
    Microsoft::WRL::ComPtr<ID3D11InputLayout>      inputLayout;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState>  rasterizerState;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthStencilState;
    Microsoft::WRL::ComPtr<ID3D11BlendState>       blendState;
    D3D11_PRIMITIVE_TOPOLOGY                       topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;

    // 缓存字节码（input layout 构建需要）
    std::vector<std::uint8_t> vsBytecode;
};

// ===============================================================
// D3D11 实现类
// ===============================================================

class D3D11RenderDevice : public stringra::render::IRenderDevice {
public:
    explicit D3D11RenderDevice(const stringra::render::RenderDeviceDesc& desc);
    ~D3D11RenderDevice() override;

    // ---- IRenderDevice ----
    std::string_view GetBackendName() const override { return "D3D11"; }
    bool IsWarp() const override { return warpEnabled_; }

    stringra::Result<stringra::render::BufferHandle> CreateBuffer(
        const stringra::render::BufferDesc& desc, const void* initialData) override;
    stringra::Result<stringra::render::TextureHandle> CreateTexture2D(
        const stringra::render::TextureDesc& desc, const void* initialData,
        std::size_t initialRowPitch) override;
    stringra::Result<stringra::render::SamplerHandle> CreateSampler(
        const stringra::render::SamplerDesc& desc) override;
    stringra::Result<stringra::render::PipelineHandle> CreatePipeline(
        const stringra::render::PipelineDesc& desc) override;

    stringra::Result<stringra::render::RenderTargetHandle> CreateRenderTarget(
        stringra::render::TextureHandle colorTexture,
        stringra::render::TextureHandle depthTexture,
        std::string_view debugName) override;

    void DestroyBuffer(stringra::render::BufferHandle handle) override;
    void DestroyTexture(stringra::render::TextureHandle handle) override;
    void DestroySampler(stringra::render::SamplerHandle handle) override;
    void DestroyPipeline(stringra::render::PipelineHandle handle) override;
    void DestroyRenderTarget(stringra::render::RenderTargetHandle handle) override;

    void BeginFrame() override;
    void EndFrame() override;
    void Present() override;
    void BindRenderTarget(stringra::render::RenderTargetHandle rt) override;
    void BindBackbuffer() override;
    stringra::Result<void> Resize(std::uint32_t w, std::uint32_t h) override;

    void SetPipeline(stringra::render::PipelineHandle pipeline) override;
    void SetViewport(float x, float y, float w, float h, float minZ, float maxZ) override;
    void SetScissor(std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom) override;
    void SetVertexBuffer(stringra::render::BufferHandle buffer, std::size_t offset) override;
    void SetIndexBuffer(stringra::render::BufferHandle buffer, std::size_t offset,
                        stringra::render::IndexFormat format) override;
    void SetConstantBuffer(std::uint32_t slot, stringra::render::BufferHandle buffer) override;
    void SetShaderResource(std::uint32_t slot, stringra::render::TextureHandle texture) override;
    void SetSampler(std::uint32_t slot, stringra::render::SamplerHandle sampler) override;
    void ClearBackbuffer(float r, float g, float b, float a, float depth) override;
    void Draw(std::uint32_t vertexCount, std::uint32_t firstVertex) override;
    void DrawIndexed(std::uint32_t indexCount, std::uint32_t firstIndex,
                     std::int32_t vertexOffset) override;

    void SetBufferDebugName(stringra::render::BufferHandle handle, std::string_view name) override;
    void SetTextureDebugName(stringra::render::TextureHandle handle, std::string_view name) override;
    stringra::Result<stringra::render::PixelColor> ReadRenderTargetPixel(
        stringra::render::RenderTargetHandle rt, std::uint32_t x, std::uint32_t y) override;
    void* GetNativeTextureView(stringra::render::TextureHandle handle) override;
    void* GetNativeDevice() override { return device_.Get(); }
    void* GetNativeContext() override { return context_.Get(); }

    // ---- 内部 ----
    stringra::Result<void> Initialize();

private:
    // 底层 D3D 对象
    Microsoft::WRL::ComPtr<IDXGIFactory>                dxgiFactory_;
    Microsoft::WRL::ComPtr<IDXGIAdapter>                dxgiAdapter_;
    Microsoft::WRL::ComPtr<ID3D11Device>                device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext>         context_;
    Microsoft::WRL::ComPtr<IDXGISwapChain>              swapChain_;

    // backbuffer + depth stencil
    Microsoft::WRL::ComPtr<ID3D11Texture2D>             backbuffer_;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView>      renderTargetView_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D>             depthStencilTexture_;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView>      depthStencilView_;

    // desc 拷贝
    stringra::render::RenderDeviceDesc desc_;
    bool                         warpEnabled_ = false;
    bool                         debugLayerEnabled_ = false;

    // 句柄表
    std::unordered_map<std::uint64_t, Microsoft::WRL::ComPtr<ID3D11Buffer>>      buffers_;
    std::unordered_map<std::uint64_t, Microsoft::WRL::ComPtr<ID3D11Texture2D>>   textures_;
    std::unordered_map<std::uint64_t, Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> textureSrv_;
    std::unordered_map<std::uint64_t, Microsoft::WRL::ComPtr<ID3D11SamplerState>> samplers_;
    std::unordered_map<std::uint64_t, std::unique_ptr<PipelineState>>           pipelines_;

    // 离屏渲染目标（M4 编辑器视口）
    struct RenderTargetState {
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView>   rtv;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilView>   dsv;
        stringra::render::TextureHandle                        colorTexture = stringra::render::kInvalidTexture;
        std::uint32_t                                    width  = 0;
        std::uint32_t                                    height = 0;
    };
    std::unordered_map<std::uint64_t, RenderTargetState> renderTargets_;

    // 当前绑定的 RT（非持有；默认指向 backbuffer）
    ID3D11RenderTargetView* currentRtv_ = nullptr;
    ID3D11DepthStencilView* currentDsv_ = nullptr;

    // 运行时句柄计数器（handle 表中 uint64_t 是 key）
    std::atomic<std::uint64_t> nextHandle_{1};

    std::uint64_t AllocHandle() { return nextHandle_.fetch_add(1); }

    // 缓存 shader 编译输出的目录
    std::string shaderCacheDir_;
};

// ===============================================================
// 实现
// ===============================================================

D3D11RenderDevice::D3D11RenderDevice(const stringra::render::RenderDeviceDesc& desc)
    : desc_(desc) {}

D3D11RenderDevice::~D3D11RenderDevice() {
    // 显式清空所有 COM 对象，确保 DeviceContext 在 device 之前释放
    buffers_.clear();
    textures_.clear();
    textureSrv_.clear();
    samplers_.clear();
    pipelines_.clear();
    renderTargets_.clear();
    currentRtv_ = nullptr;
    currentDsv_ = nullptr;
    renderTargetView_.Reset();
    depthStencilView_.Reset();
    backbuffer_.Reset();
    depthStencilTexture_.Reset();

    if (context_) {
        context_->ClearState();
        context_->Flush();
    }
    swapChain_.Reset();
    context_.Reset();
    device_.Reset();
    dxgiAdapter_.Reset();
    dxgiFactory_.Reset();
}

stringra::Result<void> D3D11RenderDevice::Initialize() {
    // -----------------------------------------------------------
    // 1. 选 adapter
    // -----------------------------------------------------------
    UINT createFlags = 0;
    if (desc_.enableDebugLayer) {
        createFlags |= D3D11_CREATE_DEVICE_DEBUG;
        debugLayerEnabled_ = true;
    }

    D3D_FEATURE_LEVEL featureLevel;
    HRESULT hr = S_FALSE;

    // 先尝试硬件设备
    if (!desc_.preferWarp) {
        D3D_FEATURE_LEVEL levels[] = {
            D3D_FEATURE_LEVEL_11_0,
        };
        hr = D3D11CreateDevice(
            nullptr,                    // adapter
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,                    // software module
            createFlags,
            levels, sizeof(levels) / sizeof(D3D_FEATURE_LEVEL),
            D3D11_SDK_VERSION,
            &device_,
            &featureLevel,
            &context_);

        if (SUCCEEDED(hr)) {
            STRINGRA_LOG_INFO("render_d3d11", "D3D11 HARDWARE device created (FL 0x{:04X})", featureLevel);
        } else {
            STRINGRA_LOG_WARN("render_d3d11",
                "D3D11 HARDWARE failed (0x{:08X}), falling back to WARP", hr);
        }
    }

    // 硬件失败或显式偏好 WARP
    if (!device_) {
        warpEnabled_ = true;
        D3D_FEATURE_LEVEL levels[] = {
            D3D_FEATURE_LEVEL_11_0,
        };
        hr = D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_WARP,
            nullptr,
            createFlags & ~D3D11_CREATE_DEVICE_DEBUG,  // WARP + debug 层某些 Windows 版本会崩
            levels, sizeof(levels) / sizeof(D3D_FEATURE_LEVEL),
            D3D11_SDK_VERSION,
            &device_,
            &featureLevel,
            &context_);

        if (FAILED(hr)) {
            return stringra::MakeError(stringra::ErrorCode::GpuError,
                fmt::format("D3D11 WARP failed (0x{:08X})", hr),
                "D3D11CreateDevice WARP");
        }
        STRINGRA_LOG_INFO("render_d3d11", "D3D11 WARP device created (FL 0x{:04X})", featureLevel);
    }

    // -----------------------------------------------------------
    // 2. 创建交换链（窗口模式）
    // -----------------------------------------------------------
    const UINT width  = desc_.backbufferWidth  > 0 ? desc_.backbufferWidth  : 1280;
    const UINT height = desc_.backbufferHeight > 0 ? desc_.backbufferHeight : 720;

    DXGI_SWAP_CHAIN_DESC scd{};
    scd.BufferDesc.Width  = width;
    scd.BufferDesc.Height = height;
    scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.BufferDesc.RefreshRate.Numerator   = 60;
    scd.BufferDesc.RefreshRate.Denominator = 1;
    scd.SampleDesc.Count   = 1;
    scd.SampleDesc.Quality = 0;
    scd.BufferUsage  = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.BufferCount  = 2;
    scd.OutputWindow = static_cast<HWND>(desc_.nativeWindow);
    scd.Windowed     = TRUE;
    scd.SwapEffect   = DXGI_SWAP_EFFECT_DISCARD;
    scd.Flags        = 0;

    // 从 device 拿到 DXGI factory
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    hr = device_->QueryInterface(__uuidof(IDXGIDevice),
                                reinterpret_cast<void**>(dxgiDevice.GetAddressOf()));
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            "QueryInterface IDXGIDevice failed", "D3D11RenderDevice::Initialize");
    }

    hr = dxgiDevice->GetParent(__uuidof(IDXGIAdapter),
                               reinterpret_cast<void**>(dxgiAdapter_.GetAddressOf()));
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            "GetParent IDXGIAdapter failed", "D3D11RenderDevice::Initialize");
    }

    hr = dxgiAdapter_->GetParent(__uuidof(IDXGIFactory),
                                 reinterpret_cast<void**>(dxgiFactory_.GetAddressOf()));
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            "GetParent IDXGIFactory failed", "D3D11RenderDevice::Initialize");
    }

    if (desc_.nativeWindow != nullptr) {
        hr = dxgiFactory_->CreateSwapChain(device_.Get(), &scd, &swapChain_);
        if (FAILED(hr)) {
            return stringra::MakeError(stringra::ErrorCode::GpuError,
                fmt::format("CreateSwapChain failed (0x{:08X})", hr),
                "D3D11RenderDevice::Initialize");
        }
        STRINGRA_LOG_INFO("render_d3d11", "swap chain created: {}x{}", width, height);
    } else {
        STRINGRA_LOG_INFO("render_d3d11", "headless mode: no swap chain (render targets only)");
    }

    // -----------------------------------------------------------
    // 3. 创建 backbuffer RT + depth stencil
    // -----------------------------------------------------------
    if (swapChain_) {
        hr = swapChain_->GetBuffer(0, __uuidof(ID3D11Texture2D),
                                   reinterpret_cast<void**>(backbuffer_.GetAddressOf()));
        if (FAILED(hr)) {
            return stringra::MakeError(stringra::ErrorCode::GpuError,
                "GetBuffer backbuffer failed", "Initialize");
        }

        hr = device_->CreateRenderTargetView(backbuffer_.Get(), nullptr, &renderTargetView_);
        if (FAILED(hr)) {
            return stringra::MakeError(stringra::ErrorCode::GpuError,
                "CreateRenderTargetView failed", "Initialize");
        }

        D3D11_TEXTURE2D_DESC depthDesc{};
        depthDesc.Width      = width;
        depthDesc.Height     = height;
        depthDesc.MipLevels  = 1;
        depthDesc.ArraySize  = 1;
        depthDesc.Format     = DXGI_FORMAT_D24_UNORM_S8_UINT;
        depthDesc.SampleDesc.Count   = 1;
        depthDesc.SampleDesc.Quality = 0;
        depthDesc.Usage      = D3D11_USAGE_DEFAULT;
        depthDesc.BindFlags  = D3D11_BIND_DEPTH_STENCIL;

        hr = device_->CreateTexture2D(&depthDesc, nullptr, &depthStencilTexture_);
        if (FAILED(hr)) {
            return stringra::MakeError(stringra::ErrorCode::GpuError,
                "CreateTexture2D depth stencil failed", "Initialize");
        }

        hr = device_->CreateDepthStencilView(depthStencilTexture_.Get(), nullptr,
                                             &depthStencilView_);
        if (FAILED(hr)) {
            return stringra::MakeError(stringra::ErrorCode::GpuError,
                "CreateDepthStencilView failed", "Initialize");
        }

        STRINGRA_LOG_INFO("render_d3d11", "render target + depth stencil ready");
    }

    // shader 缓存目录
    shaderCacheDir_ = stringra::JoinPath(
        stringra::GetExecutableDirectory(), "Shaders");

    return {};
}

// ===============================================================
// 资源创建
// ===============================================================

stringra::Result<stringra::render::BufferHandle> D3D11RenderDevice::CreateBuffer(
    const stringra::render::BufferDesc& desc, const void* initialData) {

    if (desc.byteSize == 0) {
        return stringra::MakeError(stringra::ErrorCode::InvalidArgument,
            "CreateBuffer: byteSize must be > 0", "D3D11RenderDevice::CreateBuffer");
    }

    D3D11_BUFFER_DESC bd{};
    bd.ByteWidth = static_cast<UINT>(desc.byteSize);

    switch (desc.usage) {
    case stringra::render::BufferUsage::Vertex:  bd.BindFlags = D3D11_BIND_VERTEX_BUFFER; break;
    case stringra::render::BufferUsage::Index:   bd.BindFlags = D3D11_BIND_INDEX_BUFFER;  break;
    case stringra::render::BufferUsage::Constant: bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER; break;
    case stringra::render::BufferUsage::Copy:    bd.BindFlags = 0;                        break;
    }

    // Constant buffer 必须 16 字节对齐（D3D11 要求）
    if (desc.usage == stringra::render::BufferUsage::Constant) {
        bd.ByteWidth = (bd.ByteWidth + 15) & ~15u;
    }

    // 运行时更新 constant buffer → Dynamic + Map；上传一次 → Default + InitialData
    if (desc.memory == stringra::render::MemoryUsage::Upload) {
        bd.Usage          = D3D11_USAGE_DYNAMIC;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    } else {
        bd.Usage          = D3D11_USAGE_DEFAULT;
        bd.CPUAccessFlags = 0;
    }

    D3D11_SUBRESOURCE_DATA sr{};
    if (initialData) {
        sr.pSysMem          = initialData;
        sr.SysMemPitch      = 0;
        sr.SysMemSlicePitch = 0;
    }

    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    HRESULT hr = device_->CreateBuffer(
        &bd, initialData ? &sr : nullptr, &buffer);

    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("CreateBuffer failed (0x{:08X}, {} bytes)", hr, desc.byteSize),
            desc.debugName.empty() ? "Buffer" : desc.debugName);
    }

    auto handle = AllocHandle();
    buffers_[handle] = std::move(buffer);
    return handle;
}

stringra::Result<stringra::render::TextureHandle> D3D11RenderDevice::CreateTexture2D(
    const stringra::render::TextureDesc& desc, const void* initialData,
    std::size_t initialRowPitch) {

    if (desc.width == 0 || desc.height == 0) {
        return stringra::MakeError(stringra::ErrorCode::InvalidArgument,
            "CreateTexture2D: width/height must be > 0",
            "D3D11RenderDevice::CreateTexture2D");
    }

    D3D11_TEXTURE2D_DESC td{};
    td.Width     = desc.width;
    td.Height    = desc.height;
    td.MipLevels = desc.mips;
    td.ArraySize = 1;
    td.Format    = ToDXGIFormat(desc.format);
    td.SampleDesc.Count   = 1;
    td.SampleDesc.Quality = 0;
    td.Usage     = D3D11_USAGE_DEFAULT;

    const bool isDepth = desc.format == stringra::render::TextureFormat::DepthStencil;
    if (isDepth) {
        // 深度纹理只能作为 DSV，不创建 SRV（D24S8 不能直接做 SRV）
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    } else {
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (desc.renderTarget) {
            td.BindFlags |= D3D11_BIND_RENDER_TARGET;
        }
    }

    D3D11_SUBRESOURCE_DATA sr{};
    if (initialData) {
        sr.pSysMem     = initialData;
        sr.SysMemPitch = static_cast<UINT>(initialRowPitch == 0
            ? desc.width * 4
            : initialRowPitch);
    }

    Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
    HRESULT hr = device_->CreateTexture2D(&td, initialData ? &sr : nullptr, &tex);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("CreateTexture2D failed (0x{:08X})", hr),
            desc.debugName.empty() ? "Texture" : desc.debugName);
    }

    auto handle = AllocHandle();
    textures_[handle] = std::move(tex);
    if (!isDepth) {
        // 深度纹理不建 SRV
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format        = td.Format;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MostDetailedMip = 0;
        srvDesc.Texture2D.MipLevels       = td.MipLevels;
        hr = device_->CreateShaderResourceView(textures_[handle].Get(), &srvDesc, &srv);
        if (FAILED(hr)) {
            textures_.erase(handle);
            return stringra::MakeError(stringra::ErrorCode::GpuError,
                "CreateShaderResourceView failed",
                desc.debugName.empty() ? "Texture" : desc.debugName);
        }
        textureSrv_[handle] = std::move(srv);
    }
    return handle;
}

stringra::Result<stringra::render::SamplerHandle> D3D11RenderDevice::CreateSampler(
    const stringra::render::SamplerDesc& desc) {

    D3D11_SAMPLER_DESC sd{};
    sd.MaxAnisotropy = 1;

    switch (desc.filter) {
    case stringra::render::SamplerDesc::Filter::Nearest:
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; break;
    case stringra::render::SamplerDesc::Filter::Linear:
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; break;
    case stringra::render::SamplerDesc::Filter::Anisotropic:
        sd.Filter = D3D11_FILTER_ANISOTROPIC;
        sd.MaxAnisotropy = desc.maxAnisotropy > 0 ? desc.maxAnisotropy : 16;
        break;
    }

    auto mapAddress = [](stringra::render::SamplerDesc::Address a) -> D3D11_TEXTURE_ADDRESS_MODE {
        switch (a) {
        case stringra::render::SamplerDesc::Address::Wrap:  return D3D11_TEXTURE_ADDRESS_WRAP;
        case stringra::render::SamplerDesc::Address::Clamp:  return D3D11_TEXTURE_ADDRESS_CLAMP;
        case stringra::render::SamplerDesc::Address::Mirror: return D3D11_TEXTURE_ADDRESS_MIRROR;
        case stringra::render::SamplerDesc::Address::Border: return D3D11_TEXTURE_ADDRESS_BORDER;
        }
        return D3D11_TEXTURE_ADDRESS_WRAP;
    };

    sd.AddressU = mapAddress(desc.addressU);
    sd.AddressV = mapAddress(desc.addressV);
    sd.AddressW = mapAddress(desc.addressW);
    sd.MaxLOD   = D3D11_FLOAT32_MAX;

    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler;
    HRESULT hr = device_->CreateSamplerState(&sd, &sampler);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("CreateSamplerState failed (0x{:08X})", hr), "Sampler");
    }

    auto handle = AllocHandle();
    samplers_[handle] = std::move(sampler);
    return handle;
}

stringra::Result<stringra::render::PipelineHandle> D3D11RenderDevice::CreatePipeline(
    const stringra::render::PipelineDesc& desc) {

    auto state = std::make_unique<PipelineState>();
    state->topology = ToD3DTopology(desc.topology);

    const std::string pipelineDebugName =
        desc.debugName.empty() ? std::string("Pipeline") : desc.debugName;

    // -----------------------------------------------------------
    // 1. vertex shader：预编译字节码优先，源码运行期编译回退
    // -----------------------------------------------------------
    if (!desc.vertexShader.bytecode.Empty()) {
        const auto* begin =
            static_cast<const std::uint8_t*>(desc.vertexShader.bytecode.data);
        state->vsBytecode.assign(begin, begin + desc.vertexShader.bytecode.size);
    } else if (!desc.vertexShader.source.empty()) {
        auto vsBytecode = CompileShader(
            desc.vertexShader.source,
            desc.vertexShader.entryPoint,
            desc.vertexShader.targetProfile.empty() ? "vs_5_0"
                                                   : desc.vertexShader.targetProfile,
            debugLayerEnabled_,
            shaderCacheDir_);

        if (!vsBytecode) {
            return stringra::MakeError(stringra::ErrorCode::GpuError,
                fmt::format("VS compile failed: {}", vsBytecode.error().message),
                desc.vertexShader.debugName.empty() ? pipelineDebugName
                                                    : desc.vertexShader.debugName);
        }
        state->vsBytecode = std::move(vsBytecode.value().data);
    } else {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            "no vertex shader bytecode or source provided", pipelineDebugName);
    }

    HRESULT hr = device_->CreateVertexShader(
        state->vsBytecode.data(), state->vsBytecode.size(),
        nullptr, &state->vs);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("CreateVertexShader failed (0x{:08X})", hr),
            desc.vertexShader.debugName.empty() ? pipelineDebugName
                                                : desc.vertexShader.debugName);
    }

    // -----------------------------------------------------------
    // 2. pixel shader：source/bytecode 任一非空才创建
    // -----------------------------------------------------------
    if (!desc.pixelShader.bytecode.Empty() || !desc.pixelShader.source.empty()) {
        std::vector<std::uint8_t> psBytecode;
        if (!desc.pixelShader.bytecode.Empty()) {
            const auto* begin =
                static_cast<const std::uint8_t*>(desc.pixelShader.bytecode.data);
            psBytecode.assign(begin, begin + desc.pixelShader.bytecode.size);
        } else {
            auto compiled = CompileShader(
                desc.pixelShader.source,
                desc.pixelShader.entryPoint,
                desc.pixelShader.targetProfile.empty() ? "ps_5_0"
                                                       : desc.pixelShader.targetProfile,
                debugLayerEnabled_,
                shaderCacheDir_);

            if (!compiled) {
                return stringra::MakeError(stringra::ErrorCode::GpuError,
                    fmt::format("PS compile failed: {}", compiled.error().message),
                    desc.pixelShader.debugName.empty() ? pipelineDebugName
                                                       : desc.pixelShader.debugName);
            }
            psBytecode = std::move(compiled.value().data);
        }

        hr = device_->CreatePixelShader(
            psBytecode.data(), psBytecode.size(),
            nullptr, &state->ps);
        if (FAILED(hr)) {
            return stringra::MakeError(stringra::ErrorCode::GpuError,
                fmt::format("CreatePixelShader failed (0x{:08X})", hr),
                desc.pixelShader.debugName.empty() ? pipelineDebugName
                                                   : desc.pixelShader.debugName);
        }
    }

    // -----------------------------------------------------------
    // 3. 输入布局（StandardVertex → D3D11_INPUT_ELEMENT_DESC）
    // -----------------------------------------------------------
    D3D11_INPUT_ELEMENT_DESC layout[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
          stringra::render::StandardVertex::PositionOffset,
          D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
          stringra::render::StandardVertex::NormalOffset,
          D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0,
          stringra::render::StandardVertex::UvOffset,
          D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };

    hr = device_->CreateInputLayout(
        layout, sizeof(layout) / sizeof(layout[0]),
        state->vsBytecode.data(), state->vsBytecode.size(),
        &state->inputLayout);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("CreateInputLayout failed (0x{:08X})", hr),
            desc.debugName);
    }

    // -----------------------------------------------------------
    // 4. RasterizerState
    // -----------------------------------------------------------
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode              = ToD3DFillMode(desc.rasterizer.fillMode);
    rd.CullMode              = ToD3DCullMode(desc.rasterizer.cullMode);
    rd.FrontCounterClockwise = FALSE;
    rd.DepthClipEnable       = TRUE;
    rd.ScissorEnable         = desc.rasterizer.scissorEnable ? TRUE : FALSE;

    hr = device_->CreateRasterizerState(&rd, &state->rasterizerState);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("CreateRasterizerState failed (0x{:08X})", hr), desc.debugName);
    }

    // -----------------------------------------------------------
    // 5. DepthStencilState
    // -----------------------------------------------------------
    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable    = desc.depthStencil.depthTestEnable ? TRUE : FALSE;
    dsd.DepthWriteMask = desc.depthStencil.depthWriteEnable
                         ? D3D11_DEPTH_WRITE_MASK_ALL
                         : D3D11_DEPTH_WRITE_MASK_ZERO;
    dsd.DepthFunc      = ToD3DCompare(desc.depthStencil.depthCompare);

    hr = device_->CreateDepthStencilState(&dsd, &state->depthStencilState);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("CreateDepthStencilState failed (0x{:08X})", hr), desc.debugName);
    }

    // -----------------------------------------------------------
    // 6. BlendState（MVP 默认 opaque）
    // -----------------------------------------------------------
    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0].BlendEnable = desc.blendEnable ? TRUE : FALSE;
    bd.RenderTarget[0].SrcBlend   = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend  = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp    = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha  = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].BlendOpAlpha   = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;

    hr = device_->CreateBlendState(&bd, &state->blendState);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("CreateBlendState failed (0x{:08X})", hr), desc.debugName);
    }

    auto handle = AllocHandle();
    pipelines_[handle] = std::move(state);
    return handle;
}

// ===============================================================
// 资源释放
// ===============================================================

void D3D11RenderDevice::DestroyBuffer(stringra::render::BufferHandle handle) {
    buffers_.erase(handle);
}

void D3D11RenderDevice::DestroyTexture(stringra::render::TextureHandle handle) {
    textureSrv_.erase(handle);
    textures_.erase(handle);
}

void D3D11RenderDevice::DestroySampler(stringra::render::SamplerHandle handle) {
    samplers_.erase(handle);
}

void D3D11RenderDevice::DestroyPipeline(stringra::render::PipelineHandle handle) {
    pipelines_.erase(handle);
}

stringra::Result<stringra::render::RenderTargetHandle> D3D11RenderDevice::CreateRenderTarget(
    stringra::render::TextureHandle colorTexture,
    stringra::render::TextureHandle depthTexture,
    std::string_view debugName) {

    auto colorIt = textures_.find(colorTexture);
    auto depthIt = textures_.find(depthTexture);
    if (colorIt == textures_.end() || depthIt == textures_.end()) {
        return stringra::MakeError(stringra::ErrorCode::InvalidArgument,
            "CreateRenderTarget: unknown color/depth texture handle",
            "D3D11RenderDevice::CreateRenderTarget");
    }

    RenderTargetState state;
    HRESULT hr = device_->CreateRenderTargetView(colorIt->second.Get(), nullptr, &state.rtv);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("CreateRenderTargetView failed (0x{:08X})", hr),
            std::string(debugName.empty() ? "ViewportRT" : std::string(debugName)));
    }

    hr = device_->CreateDepthStencilView(depthIt->second.Get(), nullptr, &state.dsv);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("CreateDepthStencilView failed (0x{:08X})", hr),
            std::string(debugName.empty() ? "ViewportRT" : std::string(debugName)));
    }

    D3D11_TEXTURE2D_DESC td{};
    colorIt->second->GetDesc(&td);
    state.colorTexture = colorTexture;
    state.width  = td.Width;
    state.height = td.Height;

    const auto handle = AllocHandle();
    renderTargets_[handle] = std::move(state);
    return handle;
}

void D3D11RenderDevice::DestroyRenderTarget(stringra::render::RenderTargetHandle handle) {
    renderTargets_.erase(handle);
}

void* D3D11RenderDevice::GetNativeTextureView(stringra::render::TextureHandle handle) {
    auto it = textureSrv_.find(handle);
    return it == textureSrv_.end() ? nullptr : it->second.Get();
}

stringra::Result<stringra::render::PixelColor> D3D11RenderDevice::ReadRenderTargetPixel(
    stringra::render::RenderTargetHandle rt, std::uint32_t x, std::uint32_t y) {

    auto rtIt = renderTargets_.find(rt);
    if (rtIt == renderTargets_.end()) {
        return stringra::MakeError(stringra::ErrorCode::InvalidArgument,
            fmt::format("ReadRenderTargetPixel: unknown render target handle {}", rt),
            "D3D11RenderDevice::ReadRenderTargetPixel");
    }
    if (x >= rtIt->second.width || y >= rtIt->second.height) {
        return stringra::MakeError(stringra::ErrorCode::InvalidArgument,
            fmt::format("ReadRenderTargetPixel: pixel ({}, {}) outside {}x{}",
                        x, y, rtIt->second.width, rtIt->second.height),
            "D3D11RenderDevice::ReadRenderTargetPixel");
    }

    auto texIt = textures_.find(rtIt->second.colorTexture);
    if (texIt == textures_.end()) {
        return stringra::MakeError(stringra::ErrorCode::InvalidArgument,
            "ReadRenderTargetPixel: render target color texture was destroyed",
            "D3D11RenderDevice::ReadRenderTargetPixel");
    }

    // 1x1 staging 纹理，仅拷贝目标像素
    D3D11_TEXTURE2D_DESC sd{};
    sd.Width  = 1;
    sd.Height = 1;
    sd.MipLevels = 1;
    sd.ArraySize = 1;
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.Usage  = D3D11_USAGE_STAGING;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
    HRESULT hr = device_->CreateTexture2D(&sd, nullptr, &staging);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("ReadRenderTargetPixel: staging texture failed (0x{:08X})", hr),
            "D3D11RenderDevice::ReadRenderTargetPixel");
    }

    D3D11_BOX box{};
    box.left   = x;
    box.top    = y;
    box.front  = 0;
    box.right  = x + 1;
    box.bottom = y + 1;
    box.back   = 1;
    context_->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texIt->second.Get(), 0, &box);

    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("ReadRenderTargetPixel: Map failed (0x{:08X})", hr),
            "D3D11RenderDevice::ReadRenderTargetPixel");
    }

    stringra::render::PixelColor pixel{};
    std::memcpy(pixel.data(), mapped.pData, pixel.size());
    context_->Unmap(staging.Get(), 0);
    return pixel;
}

// ===============================================================
// 帧控制
// ===============================================================

void D3D11RenderDevice::BeginFrame() {
    // 每帧重置为 backbuffer
    BindBackbuffer();
}

void D3D11RenderDevice::BindBackbuffer() {
    if (renderTargetView_ && depthStencilView_) {
        currentRtv_ = renderTargetView_.Get();
        currentDsv_ = depthStencilView_.Get();
        context_->OMSetRenderTargets(1, &currentRtv_, currentDsv_);
    } else {
        currentRtv_ = nullptr;
        currentDsv_ = nullptr;
    }
}

void D3D11RenderDevice::BindRenderTarget(stringra::render::RenderTargetHandle rt) {
    auto it = renderTargets_.find(rt);
    if (it == renderTargets_.end()) {
        STRINGRA_LOG_WARN("render", "BindRenderTarget: unknown handle {}", rt);
        return;
    }
    currentRtv_ = it->second.rtv.Get();
    currentDsv_ = it->second.dsv.Get();
    context_->OMSetRenderTargets(1, &currentRtv_, currentDsv_);
}

void D3D11RenderDevice::EndFrame() {
    context_->Flush();
}

void D3D11RenderDevice::Present() {
    if (swapChain_) {
        swapChain_->Present(1, 0);  // vsync
    }
}

stringra::Result<void> D3D11RenderDevice::Resize(std::uint32_t w, std::uint32_t h) {
    if (!swapChain_) {
        return stringra::MakeError(stringra::ErrorCode::Unsupported,
            "Resize: no swap chain (headless mode)", "D3D11RenderDevice::Resize");
    }

    // 先释放 backbuffer 相关资源
    context_->OMSetRenderTargets(0, nullptr, nullptr);
    renderTargetView_.Reset();
    backbuffer_.Reset();
    depthStencilView_.Reset();
    depthStencilTexture_.Reset();

    HRESULT hr = swapChain_->ResizeBuffers(2, w, h, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            fmt::format("ResizeBuffers failed (0x{:08X})", hr), "D3D11RenderDevice::Resize");
    }

    // 重新创建 RT
    hr = swapChain_->GetBuffer(0, __uuidof(ID3D11Texture2D),
                               reinterpret_cast<void**>(backbuffer_.GetAddressOf()));
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            "Resize GetBuffer failed", "D3D11RenderDevice::Resize");
    }
    hr = device_->CreateRenderTargetView(backbuffer_.Get(), nullptr, &renderTargetView_);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            "Resize CreateRenderTargetView failed", "D3D11RenderDevice::Resize");
    }

    D3D11_TEXTURE2D_DESC depthDesc{};
    depthDesc.Width  = w;
    depthDesc.Height = h;
    depthDesc.MipLevels = 1;
    depthDesc.ArraySize = 1;
    depthDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.Usage = D3D11_USAGE_DEFAULT;
    depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    hr = device_->CreateTexture2D(&depthDesc, nullptr, &depthStencilTexture_);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            "Resize CreateTexture2D depth failed", "D3D11RenderDevice::Resize");
    }
    hr = device_->CreateDepthStencilView(depthStencilTexture_.Get(), nullptr, &depthStencilView_);
    if (FAILED(hr)) {
        return stringra::MakeError(stringra::ErrorCode::GpuError,
            "Resize CreateDepthStencilView failed", "D3D11RenderDevice::Resize");
    }

    STRINGRA_LOG_INFO("render_d3d11", "resized to {}x{}", w, h);
    return {};
}

// ===============================================================
// 命令提交
// ===============================================================

void D3D11RenderDevice::SetPipeline(stringra::render::PipelineHandle pipeline) {
    auto it = pipelines_.find(pipeline);
    if (it == pipelines_.end() || !it->second) {
        STRINGRA_LOG_ERROR("render_d3d11", "SetPipeline: invalid handle {}", pipeline);
        return;
    }
    auto& s = *it->second;

    context_->VSSetShader(s.vs.Get(), nullptr, 0);
    context_->PSSetShader(s.ps.Get(), nullptr, 0);
    context_->IASetInputLayout(s.inputLayout.Get());
    context_->IASetPrimitiveTopology(s.topology);
    context_->RSSetState(s.rasterizerState.Get());
    context_->OMSetDepthStencilState(s.depthStencilState.Get(), 0);
    context_->OMSetBlendState(s.blendState.Get(), nullptr, 0xFFFFFFFF);
}

void D3D11RenderDevice::SetViewport(float x, float y, float w, float h,
                                     float minZ, float maxZ) {
    D3D11_VIEWPORT vp{};
    vp.TopLeftX = x;
    vp.TopLeftY = y;
    vp.Width    = w;
    vp.Height   = h;
    vp.MinDepth = minZ;
    vp.MaxDepth = maxZ;
    context_->RSSetViewports(1, &vp);
}

void D3D11RenderDevice::SetScissor(std::int32_t left, std::int32_t top,
                                   std::int32_t right, std::int32_t bottom) {
    RECT r{};
    r.left   = left;
    r.top    = top;
    r.right  = right;
    r.bottom = bottom;
    context_->RSSetScissorRects(1, &r);
}

void D3D11RenderDevice::SetVertexBuffer(stringra::render::BufferHandle buffer, std::size_t offset) {
    auto it = buffers_.find(buffer);
    if (it == buffers_.end()) return;

    // 假设 StandardVertex stride — M2 不做动态 stride
    const UINT strides[] = { static_cast<UINT>(stringra::render::StandardVertex::SizeBytes) };
    const UINT offsets[] = { static_cast<UINT>(offset) };
    ID3D11Buffer* pBuffs[] = { it->second.Get() };
    context_->IASetVertexBuffers(0, 1, pBuffs, strides, offsets);
}

void D3D11RenderDevice::SetIndexBuffer(stringra::render::BufferHandle buffer, std::size_t offset,
                                        stringra::render::IndexFormat format) {
    auto it = buffers_.find(buffer);
    if (it == buffers_.end()) return;

    DXGI_FORMAT f = (format == stringra::render::IndexFormat::UInt16)
                    ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT;
    context_->IASetIndexBuffer(it->second.Get(), f, static_cast<UINT>(offset));
}

void D3D11RenderDevice::SetConstantBuffer(std::uint32_t slot, stringra::render::BufferHandle buffer) {
    auto it = buffers_.find(buffer);
    if (it == buffers_.end()) return;

    ID3D11Buffer* p = it->second.Get();
    context_->VSSetConstantBuffers(slot, 1, &p);
    context_->PSSetConstantBuffers(slot, 1, &p);
}

void D3D11RenderDevice::SetShaderResource(std::uint32_t slot, stringra::render::TextureHandle texture) {
    // 无效句柄显式绑定 nullptr：材质从“有贴图”切到“无贴图”时不会串用上一张 SRV。
    ID3D11ShaderResourceView* p = nullptr;
    if (auto it = textureSrv_.find(texture); it != textureSrv_.end()) {
        p = it->second.Get();
    }
    context_->VSSetShaderResources(slot, 1, &p);
    context_->PSSetShaderResources(slot, 1, &p);
}

void D3D11RenderDevice::SetSampler(std::uint32_t slot, stringra::render::SamplerHandle sampler) {
    ID3D11SamplerState* p = nullptr;
    if (auto it = samplers_.find(sampler); it != samplers_.end()) {
        p = it->second.Get();
    }
    context_->VSSetSamplers(slot, 1, &p);
    context_->PSSetSamplers(slot, 1, &p);
}

void D3D11RenderDevice::ClearBackbuffer(float r, float g, float b, float a, float depth) {
    if (currentRtv_ != nullptr) {
        const float rgba[4] = { r, g, b, a };
        context_->ClearRenderTargetView(currentRtv_, rgba);
    }
    if (currentDsv_ != nullptr) {
        context_->ClearDepthStencilView(currentDsv_,
            D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, depth, 0);
    }
}

void D3D11RenderDevice::Draw(std::uint32_t vertexCount, std::uint32_t firstVertex) {
    context_->Draw(vertexCount, firstVertex);
}

void D3D11RenderDevice::DrawIndexed(std::uint32_t indexCount, std::uint32_t firstIndex,
                                    std::int32_t vertexOffset) {
    context_->DrawIndexed(indexCount, firstIndex, vertexOffset);
}

// ===============================================================
// 调试
// ===============================================================

void D3D11RenderDevice::SetBufferDebugName(stringra::render::BufferHandle handle, std::string_view name) {
    auto it = buffers_.find(handle);
    if (it != buffers_.end() && debugLayerEnabled_) {
        const std::string n(name);
        it->second->SetPrivateData(WKPDID_D3DDebugObjectName,
                                   static_cast<UINT>(n.size()), n.data());
    }
}

void D3D11RenderDevice::SetTextureDebugName(stringra::render::TextureHandle handle, std::string_view name) {
    auto it = textures_.find(handle);
    if (it != textures_.end() && debugLayerEnabled_) {
        const std::string n(name);
        it->second->SetPrivateData(WKPDID_D3DDebugObjectName,
                                    static_cast<UINT>(n.size()), n.data());
    }
}

// ===============================================================
// 工厂
// ===============================================================

stringra::Result<std::unique_ptr<stringra::render::IRenderDevice>> CreateD3D11RenderDevice(
    const stringra::render::RenderDeviceDesc& desc) {

    auto device = std::make_unique<D3D11RenderDevice>(desc);
    auto initResult = device->Initialize();
    if (!initResult) {
        return stringra::MakeError(initResult.error().code,
            initResult.error().message, initResult.error().context);
    }
    return std::unique_ptr<stringra::render::IRenderDevice>(std::move(device));
}

} // namespace stringra::render_d3d11
