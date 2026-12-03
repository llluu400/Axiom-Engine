#pragma once

#include "stringra/core/Result.h"
#include "stringra/platform/NativeHandle.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace stringra {

struct WindowDesc {
    std::string title = "Stringra";
    std::uint32_t width = 1280;
    std::uint32_t height = 720;
    bool resizable = true;
    bool highDpi = true;
};

// 生命周期由 IPlatform 持有。
class IWindow {
public:
    virtual ~IWindow() = default;

    [[nodiscard]] virtual std::uint32_t GetWidth() const = 0;    // 逻辑像素（UI 坐标）
    [[nodiscard]] virtual std::uint32_t GetHeight() const = 0;
    [[nodiscard]] virtual std::uint32_t GetPixelWidth() const = 0;   // 实际渲染像素
    [[nodiscard]] virtual std::uint32_t GetPixelHeight() const = 0;

    [[nodiscard]] virtual float GetDpiScale() const = 0;
    [[nodiscard]] virtual bool IsMinimized() const = 0;
    [[nodiscard]] virtual bool WantsClose() const = 0;
    // 用户取消"未保存提示"后清除窗口关闭请求，避免每帧重复弹窗。
    virtual void ClearCloseRequest() = 0;

    virtual void SetTitle(std::string_view title) = 0;
    [[nodiscard]] virtual NativeWindowHandle GetNativeHandle() const = 0;
};

} // namespace stringra
