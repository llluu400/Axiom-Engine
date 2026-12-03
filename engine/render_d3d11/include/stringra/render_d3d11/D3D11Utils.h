#pragma once

// COM 智能指针：D3D11 后端内部使用，不泄漏到公共头。
// 采用最小实现（AddRef/Release），禁止 Copy，只允许 Move。

#include <wrl/client.h>
#include <windows.h>

// import 常用 D3D11 头（这里放在一个文件里减少重复 #include）
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <dxgidebug.h>

#include <string>
#include <string_view>
#include <system_error>

namespace stringra::render_d3d11 {

// HRESULT → std::string 错误消息
std::string HresultToString(HRESULT hr);
std::string HresultName(HRESULT hr);

// 统一错误码：D3D11 后端内部使用
enum class D3DError {
    None = 0,
    CreateDevice,
    CreateSwapChain,
    CreateBuffer,
    CreateTexture,
    CreateSampler,
    CreateRasterizerState,
    CreateDepthStencilState,
    CreateBlendState,
    CompileShader,
    CreateInputLayout,
    Unknown,
};

// 编译选项
struct CompileOptions {
    std::string targetProfile;  // "vs_5_0" / "ps_5_0"
    bool        debugBuild = false;
};

} // namespace stringra::render_d3d11
