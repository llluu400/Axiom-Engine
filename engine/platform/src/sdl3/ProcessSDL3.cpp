#include "stringra/platform/Process.h"

#include <array>
#include <cstdio>
#include <string>

#if defined(_WIN32)
#  define STRINGRA_POPEN _popen
#  define STRINGRA_PCLOSE _pclose
#else
#  include <sys/wait.h>
#  define STRINGRA_POPEN popen
#  define STRINGRA_PCLOSE pclose
#endif

namespace stringra {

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

    FILE* pipe = STRINGRA_POPEN(shell.c_str(), "r");
    if (pipe == nullptr) {
        return Result<ProcessResult>(MakeError(ErrorCode::IoError, "failed to start process"));
    }

    ProcessResult result;
    std::array<char, 4096> buffer{};
    while (std::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result.output += buffer.data();
    }

    const int status = STRINGRA_PCLOSE(pipe);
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

} // namespace stringra
