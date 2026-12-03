#pragma once

namespace stringra {

// 平台原生窗口句柄。公共头不暴露 HWND/SDL_Window 类型。
struct NativeWindowHandle {
    void* hwnd = nullptr;   // Win32 下为 HWND（渲染后端用）
    void* window = nullptr; // 平台自身窗口对象（M4：SDL_Window*，ImGui SDL3 后端用）
};

} // namespace stringra
