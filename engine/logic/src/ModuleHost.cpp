#include "ax/logic/ModuleHost.h"

#include "ax/platform/DynamicLibrary.h"

#include <cstring>
#include <utility>

namespace ax::logic {

ModuleHost::~ModuleHost() = default;

Result<std::unique_ptr<ModuleHost>> ModuleHost::Load(const std::string& path) {
    auto libraryResult = ax::LoadDynamicLibrary(path);
    if (!libraryResult.ok()) {
        return libraryResult.error();
    }

    auto host = std::unique_ptr<ModuleHost>(new ModuleHost());
    host->library_ = std::move(libraryResult.value());
    host->path_ = path;

    auto symbol = host->library_->FindSymbol("AxGetModuleDesc");
    if (!symbol.ok()) {
        return MakeError(ErrorCode::ModuleLoadError,
                         "missing AxGetModuleDesc export", path);
    }

    AxGetModuleDescFn getDesc = nullptr;
    static_assert(sizeof(getDesc) == sizeof(void*), "function pointer size mismatch");
    std::memcpy(&getDesc, &symbol.value(), sizeof(getDesc));
    if (getDesc == nullptr) {
        return MakeError(ErrorCode::ModuleLoadError, "AxGetModuleDesc is null", path);
    }

    const AxModuleDesc* desc = getDesc();
    if (desc == nullptr) {
        return MakeError(ErrorCode::ModuleLoadError, "module descriptor is null", path);
    }
    if (desc->abiVersion != AX_MODULE_ABI_VERSION) {
        return MakeError(ErrorCode::ModuleLoadError,
                         "ABI version mismatch (host " +
                             std::to_string(AX_MODULE_ABI_VERSION) + ", module " +
                             std::to_string(desc->abiVersion) + ")",
                         path);
    }
    if (desc->structSize < sizeof(AxModuleDesc)) {
        return MakeError(ErrorCode::ModuleLoadError, "module descriptor too small", path);
    }
    if (desc->name == nullptr || desc->name[0] == '\0') {
        return MakeError(ErrorCode::ModuleLoadError, "module name is empty", path);
    }
    if (desc->createInstance == nullptr || desc->destroyInstance == nullptr ||
        desc->updateInstance == nullptr) {
        return MakeError(ErrorCode::ModuleLoadError,
                         "module lifecycle function is null", path);
    }

    host->desc_ = desc;
    return host;
}

std::string_view ModuleHost::Name() const {
    return desc_ != nullptr && desc_->name != nullptr ? std::string_view(desc_->name)
                                                      : std::string_view();
}

void* ModuleHost::CreateInstance(const AxHostApi* host, std::uint64_t entity,
                                 const std::string& propertiesJson) const {
    if (desc_ == nullptr || desc_->createInstance == nullptr) return nullptr;
    try {
        return desc_->createInstance(host, entity, propertiesJson.c_str());
    } catch (...) {
        return nullptr;
    }
}

void ModuleHost::DestroyInstance(void* instance) const {
    if (instance == nullptr || desc_ == nullptr || desc_->destroyInstance == nullptr) return;
    try {
        desc_->destroyInstance(instance);
    } catch (...) {
        // 模块异常不得传播到引擎主循环（ABI 约定禁止，但运行时兜底）。
    }
}

void ModuleHost::UpdateInstance(void* instance, float deltaSeconds) const {
    if (instance == nullptr || desc_ == nullptr || desc_->updateInstance == nullptr) return;
    try {
        desc_->updateInstance(instance, deltaSeconds);
    } catch (...) {
        // 同上：单个模块异常不拖垮编辑器。
    }
}

} // namespace ax::logic
