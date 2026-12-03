#pragma once

#include "stringra/core/Log.h"
#include "stringra/core/Types.h"

#include <cstdlib>
#include <string>
#include <string_view>

#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace stringra::detail {

// 断言失败：写 critical 日志；Debug 下触发断点；随后终止进程，避免半一致状态继续运行。
inline void AssertFailure(const char* expression,
                          std::string_view message,
                          const char* file,
                          int line) {
    const std::string text = fmt::format("assertion failed: ({}) at {}:{}: {}",
                                         expression, file, line, message);
    Log::Write(LogLevel::Critical, "assert", text);

#if defined(_MSC_VER)
    __debugbreak();
#endif
    std::abort();
}

} // namespace stringra::detail

#define STRINGRA_ASSERT(condition, message)                                      \
    do {                                                                   \
        if (!(condition)) {                                                \
            ::stringra::detail::AssertFailure(#condition, (message), __FILE__,   \
                                        __LINE__);                         \
        }                                                                  \
    } while (false)
