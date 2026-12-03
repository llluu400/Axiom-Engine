#pragma once

#include "stringra/core/Result.h"

#include <string>
#include <string_view>

namespace stringra {

struct ProcessResult {
    int         exitCode = 0;
    std::string output;
};

// 同步执行命令并捕获合并后的 stdout/stderr（模块构建用）。
// workingDirectory 为空时使用当前进程工作目录。
Result<ProcessResult> RunProcessCapture(std::string_view command,
                                        std::string_view workingDirectory = {});

} // namespace stringra
