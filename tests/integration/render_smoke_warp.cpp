#include "stringra/render/IRenderDevice.h"
#include "stringra/render/RenderTypes.h"
#include "stringra/render_d3d11/D3D11Device.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <utility>

using namespace stringra;

// AC-05：WARP 设备 + 离屏 RT + 清屏后像素读回。
TEST_CASE("WARP 离屏 RT 清屏后像素读回", "[integration][warp]") {
    render::RenderDeviceDesc desc;
    desc.nativeWindow    = nullptr;  // headless：不创建交换链
    desc.backbufferWidth = 64;
    desc.backbufferHeight = 64;
    desc.enableDebugLayer = false;   // WARP + debug 层部分 Windows 版本会崩
    desc.preferWarp       = true;

    auto deviceResult = render_d3d11::CreateD3D11RenderDevice(desc);
    REQUIRE(deviceResult.ok());
    std::unique_ptr<render::IRenderDevice> device = std::move(deviceResult.value());

    constexpr std::uint32_t kSize = 64;

    render::TextureDesc colorDesc;
    colorDesc.width        = kSize;
    colorDesc.height       = kSize;
    colorDesc.format       = render::TextureFormat::RGBA8;
    colorDesc.renderTarget = true;
    colorDesc.debugName    = "SmokeColor";
    auto colorTexture = device->CreateTexture2D(colorDesc);
    REQUIRE(colorTexture.ok());

    render::TextureDesc depthDesc;
    depthDesc.width     = kSize;
    depthDesc.height    = kSize;
    depthDesc.format    = render::TextureFormat::DepthStencil;
    depthDesc.debugName = "SmokeDepth";
    auto depthTexture = device->CreateTexture2D(depthDesc);
    REQUIRE(depthTexture.ok());

    auto rtResult = device->CreateRenderTarget(
        colorTexture.value(), depthTexture.value(), "SmokeRT");
    REQUIRE(rtResult.ok());
    const auto rt = rtResult.value();

    device->BeginFrame();
    device->BindRenderTarget(rt);
    device->ClearBackbuffer(0.2f, 0.4f, 0.8f, 1.0f, 1.0f);
    device->EndFrame();

    auto pixel = device->ReadRenderTargetPixel(rt, kSize / 2, kSize / 2);
    REQUIRE(pixel.ok());

    // UNORM8 量化：0.2 → 51, 0.4 → 102, 0.8 → 204, 1.0 → 255（允许 ±1）
    const auto near = [](std::uint8_t actual, int expected) {
        return actual >= expected - 1 && actual <= expected + 1;
    };
    REQUIRE(near(pixel.value()[0], 51));
    REQUIRE(near(pixel.value()[1], 102));
    REQUIRE(near(pixel.value()[2], 204));
    REQUIRE(near(pixel.value()[3], 255));

    // 越界坐标必须返回错误而不是崩溃
    REQUIRE_FALSE(device->ReadRenderTargetPixel(rt, kSize, 0).ok());

    device->DestroyRenderTarget(rt);
    device->DestroyTexture(colorTexture.value());
    device->DestroyTexture(depthTexture.value());
}
