#pragma once

#include "ax/core/Result.h"
#include "ax/logic/ModuleApi.h"

#include <memory>
#include <string>
#include <string_view>

namespace ax {
class IDynamicLibrary;
}

namespace ax::logic {

// 单个已加载模块。析构时卸载动态库；宿主需先销毁所有实例。
class ModuleHost {
public:
    static Result<std::unique_ptr<ModuleHost>> Load(const std::string& path);

    ~ModuleHost();

    ModuleHost(const ModuleHost&) = delete;
    ModuleHost& operator=(const ModuleHost&) = delete;

    [[nodiscard]] bool IsValid() const { return desc_ != nullptr; }
    [[nodiscard]] std::string_view Name() const;
    [[nodiscard]] std::string_view Path() const { return path_; }

    void* CreateInstance(const AxHostApi* host, std::uint64_t entity,
                         const std::string& propertiesJson) const;
    void DestroyInstance(void* instance) const;
    void UpdateInstance(void* instance, float deltaSeconds) const;

private:
    ModuleHost() = default;

    std::unique_ptr<ax::IDynamicLibrary> library_;
    const AxModuleDesc* desc_ = nullptr;
    std::string path_;
};

} // namespace ax::logic
