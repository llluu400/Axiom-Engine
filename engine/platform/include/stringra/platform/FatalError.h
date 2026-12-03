#pragma once

// 启动期致命错误提示：Windows 弹出模态错误框，其他平台写入 stderr。
// 设计为 header-only，避免平台层为一行提示引入额外源文件。

#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace stringra {

inline void ShowFatalError(std::string_view title, std::string_view message) {
#if defined(_WIN32)
    auto toWide = [](std::string_view text) -> std::wstring {
        if (text.empty()) return {};
        const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                               static_cast<int>(text.size()),
                                               nullptr, 0);
        if (length <= 0) return {};
        std::wstring wide(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                            wide.data(), length);
        return wide;
    };

    const std::wstring wideTitle   = toWide(title);
    const std::wstring wideMessage = toWide(message);
    MessageBoxW(nullptr, wideMessage.c_str(), wideTitle.c_str(),
                MB_OK | MB_ICONERROR | MB_TASKMODAL);
#else
    std::fprintf(stderr, "%.*s\n%.*s\n",
                 static_cast<int>(title.size()), title.data(),
                 static_cast<int>(message.size()), message.data());
#endif
}

} // namespace stringra
