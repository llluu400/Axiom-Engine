#pragma once

#include "stringra/core/Result.h"
#include "stringra/platform/Window.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace stringra {

class IInput;

class IPlatform {
public:
    // 原生事件回调（M4：编辑器把 SDL_Event 交给 ImGui SDL3 后端）。
    // nativeEvent 指向后端原生事件（SDL3: SDL_Event*），仅在回调期间有效。
    using NativeEventCallback = std::function<void(const void* nativeEvent)>;

    virtual ~IPlatform() = default;

    // 窗口所有权归平台；返回的指针在平台析构前有效。
    virtual Result<IWindow*> CreateWindow(const WindowDesc& desc) = 0;
    virtual IInput& Input() = 0;

    // 处理本帧所有系统事件（同时清理上一帧的边沿状态）。
    virtual void PumpEvents() = 0;

    // 注册原生事件回调；每个系统事件在平台处理前回调一次。
    virtual void SetEventCallback(NativeEventCallback callback) = 0;

    [[nodiscard]] virtual double GetMonotonicSeconds() const = 0;
    [[nodiscard]] virtual bool WantsQuit() const = 0;
    [[nodiscard]] virtual std::string_view GetName() const = 0;

    // 返回本帧被拖入窗口的绝对路径，并清空队列。
    virtual std::vector<std::string> TakeDroppedFiles() = 0;

    // 启用/关闭文本输入（IME）。
    virtual void SetTextInputEnabled(bool enabled) = 0;
    virtual void SetRelativeMouseMode(bool enabled) = 0;
};

[[nodiscard]] Result<std::unique_ptr<IPlatform>> CreatePlatform();

// 可执行文件所在目录（不含尾部分隔符）。可在 CreatePlatform 之前调用。
[[nodiscard]] std::string GetExecutableDirectory();

} // namespace stringra
