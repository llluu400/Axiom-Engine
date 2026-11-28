#include "ax/core/Log.h"
#include "ax/core/Path.h"
#include "ax/render_d3d11/D3D11ShaderCompiler.h"

#if defined(AX_ENABLE_RUNTIME_SHADER_COMPILE) && AX_ENABLE_RUNTIME_SHADER_COMPILE
#include <d3dcompiler.h>
#include <windows.h>
#endif

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace ax::render_d3d11 {

bool RuntimeCompilationEnabled() {
#if defined(AX_ENABLE_RUNTIME_SHADER_COMPILE) && AX_ENABLE_RUNTIME_SHADER_COMPILE
    return true;
#else
    return false;
#endif
}

#if defined(AX_ENABLE_RUNTIME_SHADER_COMPILE) && AX_ENABLE_RUNTIME_SHADER_COMPILE

namespace {

void PrintShaderMessages(ID3DBlob* errorBlob, std::string_view context) {
    if (!errorBlob) return;
    const auto* msg = reinterpret_cast<const char*>(errorBlob->GetBufferPointer());
    AX_LOG_ERROR("render_d3d11", "shader compile [{}]:\n{}", context, msg);
}

// 简单哈希：用于生成 shaders 源码+选项的缓存键。
std::uint64_t Hash64(std::string_view data) {
    // FNV-1a 64-bit
    std::uint64_t h = 14695981039346656037ULL;
    for (char c : data) {
        h ^= static_cast<std::uint64_t>(static_cast<unsigned char>(c));
        h *= 1099511628211ULL;
    }
    return h;
}

fs::path MakeCachePath(std::string_view cacheDir,
                       std::string_view targetProfile,
                       std::string_view entryPoint,
                       std::string_view sourceHash) {
    fs::path dir(cacheDir.data(), cacheDir.size());
    return dir / fmt::format("{}_{}_{}.cso", targetProfile, entryPoint, sourceHash);
}

} // namespace

Result<ShaderBytecode> CompileShader(
    std::string_view hlslSource,
    std::string_view entryPoint,
    std::string_view targetProfile,
    bool             debugBuild,
    std::string_view cacheDir) {

    std::string sourceHash = fmt::format("{:016x}", Hash64(hlslSource));
    if (!cacheDir.empty()) {
        auto cachePath = MakeCachePath(cacheDir, targetProfile, entryPoint, sourceHash);
        if (fs::exists(cachePath)) {
            std::ifstream f(cachePath, std::ios::binary | std::ios::ate);
            if (f.is_open()) {
                auto size = f.tellg();
                f.seekg(0);
                ShaderBytecode bc;
                bc.data.resize(static_cast<std::size_t>(size));
                if (f.read(reinterpret_cast<char*>(bc.data.data()), size)) {
                    AX_LOG_DEBUG("render_d3d11", "shader cache hit: {}", cachePath.string());
                    return bc;
                }
            }
        }
    }

    // 运行时编译
    UINT compileFlags = 0;
    if (debugBuild) {
        compileFlags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
    } else {
        compileFlags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
    }

    Microsoft::WRL::ComPtr<ID3DBlob> bytecode;
    Microsoft::WRL::ComPtr<ID3DBlob> errorBlob;

    HRESULT hr = D3DCompile(
        hlslSource.data(), hlslSource.size(),
        nullptr,                     // source name (for errors)
        nullptr,                     // defines
        nullptr,                     // include resolver
        entryPoint.data(),
        targetProfile.data(),
        compileFlags,
        0,                           // effect flags
        &bytecode,
        &errorBlob);

    if (FAILED(hr)) {
        PrintShaderMessages(errorBlob.Get(),
            fmt::format("{}:{} (hr=0x{:08X})", targetProfile, entryPoint, hr));
        return ax::MakeError(ax::ErrorCode::GpuError,
            fmt::format("shader compile failed (0x{:08X})", hr),
            fmt::format("{}:{}", targetProfile, entryPoint));
    }

    ShaderBytecode bc;
    bc.data.assign(
        reinterpret_cast<const std::uint8_t*>(bytecode->GetBufferPointer()),
        reinterpret_cast<const std::uint8_t*>(bytecode->GetBufferPointer()) +
            bytecode->GetBufferSize());

    // 落盘缓存
    if (!cacheDir.empty()) {
        auto cachePath = MakeCachePath(cacheDir, targetProfile, entryPoint, sourceHash);
        std::error_code ec;
        fs::create_directories(cachePath.parent_path(), ec);
        if (!ec) {
            std::ofstream f(cachePath, std::ios::binary);
            if (f.is_open()) {
                f.write(reinterpret_cast<const char*>(bc.data.data()),
                        static_cast<std::streamsize>(bc.data.size()));
                AX_LOG_DEBUG("render_d3d11", "shader cached: {}", cachePath.string());
            }
        }
    }

    return bc;
}

#else // !AX_ENABLE_RUNTIME_SHADER_COMPILE

Result<ShaderBytecode> CompileShader(
    std::string_view /*hlslSource*/,
    std::string_view entryPoint,
    std::string_view targetProfile,
    bool             /*debugBuild*/,
    std::string_view /*cacheDir*/) {
    return ax::MakeError(ax::ErrorCode::Unsupported,
        fmt::format("runtime shader compilation is disabled ({}:{}); "
                    "provide precompiled bytecode instead",
                    targetProfile, entryPoint),
        "CompileShader");
}

#endif // AX_ENABLE_RUNTIME_SHADER_COMPILE

} // namespace ax::render_d3d11
