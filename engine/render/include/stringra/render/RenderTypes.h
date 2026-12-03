#pragma once

#include "stringra/core/Types.h"
#include "stringra/math/Math.h"
#include "stringra/render/Handles.h"
#include "stringra/render/ShaderBlob.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace stringra::render {

// ---------------------------------------------------------------
// 基础枚举
// ---------------------------------------------------------------
enum class PrimitiveTopology : std::uint8_t {
    PointList,
    LineList,
    LineStrip,
    TriangleList,
    TriangleStrip,
};

enum class IndexFormat : std::uint8_t {
    UInt16,
    UInt32,
};

enum class TextureFormat : std::uint8_t {
    Unknown,
    RGBA8,        // 8-bit RGBA, UNORM
    R32Float,     // 单通道 32-bit float
    DepthStencil, // 深度模板（后端自行选择具体格式）
};

enum class BufferUsage : std::uint8_t {
    Vertex,
    Index,
    Constant,
    Copy,
};

enum class MemoryUsage : std::uint8_t {
    Default,  // GPU-only，上传后不再修改
    Upload,   // CPU 可写，每帧更新（如 constant buffer）
};

enum class CullMode : std::uint8_t {
    None,
    Front,
    Back,  // 默认
};

enum class FillMode : std::uint8_t {
    Solid,
    Wireframe,
};

enum class DepthCompare : std::uint8_t {
    Never,
    Less,        // 默认
    Equal,
    LessEqual,
    Greater,
    NotEqual,
    GreaterEqual,
    Always,
};

// ---------------------------------------------------------------
// 描述结构体
// ---------------------------------------------------------------
struct RenderDeviceDesc {
    // 原生窗口指针。Win32 下为 HWND；由平台层（stringra_platform）提取后传入。
    // stringra_render 不链接 stringra_platform，只接收 POD 指针（P-03）。
    void*         nativeWindow = nullptr;
    std::uint32_t backbufferWidth  = 1280;
    std::uint32_t backbufferHeight = 720;
    bool          enableDebugLayer = true;
    bool          preferWarp       = false;  // 强制软光栅（CI 用）
};

struct BufferDesc {
    std::size_t   byteSize = 0;
    BufferUsage   usage    = BufferUsage::Vertex;
    MemoryUsage   memory   = MemoryUsage::Default;
    std::string   debugName;
};

struct TextureDesc {
    std::uint32_t  width  = 0;
    std::uint32_t  height = 0;
    std::uint32_t  mips   = 1;
    TextureFormat  format = TextureFormat::RGBA8;
    bool           renderTarget = false;
    std::string    debugName;
};

struct SamplerDesc {
    enum class Filter : std::uint8_t { Nearest, Linear, Anisotropic };
    enum class Address : std::uint8_t { Wrap, Clamp, Mirror, Border };

    Filter filter = Filter::Linear;
    Address addressU = Address::Wrap;
    Address addressV = Address::Wrap;
    Address addressW = Address::Wrap;
    std::uint32_t maxAnisotropy = 1;
};

struct DepthStencilDesc {
    bool         depthTestEnable = true;
    bool         depthWriteEnable = true;
    DepthCompare depthCompare = DepthCompare::Less;
};

struct RasterizerDesc {
    CullMode cullMode     = CullMode::Back;
    FillMode fillMode     = FillMode::Solid;
    bool     scissorEnable = false;
};

// Shader 描述：后端优先使用预编译字节码；bytecode 为空时回退到 HLSL 源码
// 运行期编译（仅在开启 STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE 的构建中可用）。
struct ShaderDesc {
    ShaderBlobView bytecode{};    // 预编译 DXBC；空则按 source 运行期编译
    std::string    source;        // HLSL 源码字符串
    std::string    entryPoint;    // "main"
    std::string    targetProfile; // "vs_5_0" / "ps_5_0"
    std::string    debugName;
};

struct PipelineDesc {
    ShaderDesc              vertexShader;
    ShaderDesc              pixelShader;
    std::vector<std::uint8_t> vertexLayoutBytecode;  // 后端描述顶点输入布局的序列化数据
    PrimitiveTopology       topology = PrimitiveTopology::TriangleList;
    DepthStencilDesc        depthStencil;
    RasterizerDesc          rasterizer;
    bool                    blendEnable = false;  // MVP 默认 opaque
    std::string             debugName;
};

// ---------------------------------------------------------------
// 常量缓冲布局
// 说明：glm 与 HLSL 默认都是列主序（matrix[0] = 列 0），
//       直接把 glm::mat4 字节上传到 HLSL float4x4 即可对齐，
//       不需要 HLSL row_major 修饰，也不需要 C++ 端转置。
// ---------------------------------------------------------------

// CB_PerFrame：slot 0
struct alignas(16) CBPerFrame {
    glm::mat4 viewProj;
    glm::vec4 cameraPos;      // w = 1
    glm::vec4 lightDirCount;  // xyz = 平行光方向（世界空间，已归一化），w = 点光数量
    glm::vec4 lightColor;     // RGB = 平行光颜色，A = 平行光强度
};

// CB_PerLight：slot 1
static constexpr std::size_t kMaxPointLights = 8;
struct alignas(16) CBPerLight {
    // 每个点光占 2 个 float4：位置+范围，颜色+强度
    struct alignas(16) PointLight {
        glm::vec4 positionRange;  // xyz = 世界位置, w = 影响范围
        glm::vec4 colorIntensity; // rgb = 颜色, a = 强度
    };
    PointLight pointLights[kMaxPointLights];
};

// CB_PerObject：slot 2
struct alignas(16) CBPerObject {
    glm::mat4 model;          // row_major
    glm::mat4 normalMatrix;   // row_major（逆转置，非等比缩放时正确）
    glm::vec4 albedo;         // rgb = 漫反射色, a = metallic
    glm::vec4 materialParams; // x = smoothness, y = 是否采样 albedo 纹理, zw 保留
};

// 读回的单像素颜色（RGBA8，8-bit UNORM）
using PixelColor = std::array<std::uint8_t, 4>;

} // namespace stringra::render
