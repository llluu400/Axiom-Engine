#include "ax/platform/Process.h"

#include <array>
#include <cstdio>
#include <string>

#if defined(_WIN32)
#  define AX_POPEN _popen
#  define AX_PCLOSE _pclose
#else
#  include <sys/wait.h>
#  define AX_POPEN popen
#  define AX_PCLOSE pclose
#endif

namespace ax {

Result<ProcessResult> RunProcessCapture(std::string_view command,
                                        std::string_view workingDirectory) {
    if (command.empty()) {
        return Result<ProcessResult>(MakeError(ErrorCode::InvalidArgument, "empty command"));
    }

    std::string shell;
    if (!workingDirectory.empty()) {
#if defined(_WIN32)
        shell = "cd /d \"" + std::string(workingDirectory) + "\" && ";
#else
        shell = "cd '" + std::string(workingDirectory) + "' && ";
#endif
    }
    shell += std::string(command);
    shell += " 2>&1";

    FILE* pipe = AX_POPEN(shell.c_str(), "r");
    if (pipe == nullptr) {
        return Result<ProcessResult>(MakeError(ErrorCode::IoError, "failed to start process"));
    }

    ProcessResult result;
    std::array<char, 4096> buffer{};
    while (std::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result.output += buffer.data();
    }

    const int status = AX_PCLOSE(pipe);
#if defined(_WIN32)
    result.exitCode = status;
#else
    if (WIFEXITED(status)) {
        result.exitCode = WEXITSTATUS(status);
    } else {
        result.exitCode = -1;
    }
#endif
    return result;
}

} // namespace ax
