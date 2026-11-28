#pragma once

#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

namespace ax {

// 启动期不可恢复错误提示（A4）。
// Windows 下弹出模态对话框，让“双击启动失败”的用户能看到原因与日志路径；
// 其他平台写 stderr。
// 自动化场景（--frames 冒烟 / CI）必须由调用方跳过，否则会阻塞等待点击。
inline void ShowFatalError(std::string_view title, std::string_view message) {
#if defined(_WIN32)
    auto toWide = [](std::string_view text) {
        if (text.empty()) return std::wstring();
        const int length = ::MultiByteToWideChar(
            CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        if (length <= 0) return std::wstring();
        std::wstring wide(static_cast<std::size_t>(length), L'\0');
        ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                              wide.data(), length);
        return wide;
    };
    const std::wstring wideTitle = toWide(title);
    const std::wstring wideMessage = toWide(message);
    ::MessageBoxW(nullptr, wideMessage.c_str(), wideTitle.c_str(),
                  MB_OK | MB_ICONERROR | MB_TASKMODAL);
#else
    std::fprintf(stderr, "[%s] %s\n", std::string(title).c_str(),
                 std::string(message).c_str());
    std::fflush(stderr);
#endif
}

} // namespace ax
