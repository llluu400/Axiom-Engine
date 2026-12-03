#pragma once

#include "stringra/core/Result.h"

#include <memory>
#include <string>
#include <string_view>

namespace stringra {

// 热重载逻辑模块时，宿主需要加载/卸载 DLL。符号查找返回 void*（由调用方转函数指针）。
class IDynamicLibrary {
public:
    virtual ~IDynamicLibrary() = default;
    [[nodiscard]] virtual Result<void*> FindSymbol(std::string_view name) = 0;
    [[nodiscard]] virtual std::string_view GetPath() const = 0;
};

[[nodiscard]] Result<std::unique_ptr<IDynamicLibrary>> LoadDynamicLibrary(const std::string& path);

} // namespace stringra
