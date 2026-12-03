#include "stringra/platform/DynamicLibrary.h"

#include <SDL3/SDL.h>

#include <string>
#include <utility>

namespace {

// SDL3 用不透明的 SDL_SharedObject* 与函数指针类型。对外只暴露 void*，
// 这里做一次指针宽度一致的转换（Windows/Linux 上函数指针与数据指针同宽）。
void* ToOpaquePointer(SDL_FunctionPointer functionPointer) {
    union PointerCast {
        SDL_FunctionPointer function;
        void* object;
    } cast{};
    cast.function = functionPointer;
    return cast.object;
}

class SdlDynamicLibrary final : public stringra::IDynamicLibrary {
public:
    SdlDynamicLibrary(SDL_SharedObject* handle, std::string path)
        : handle_(handle), path_(std::move(path)) {}

    ~SdlDynamicLibrary() override {
        if (handle_ != nullptr) {
            SDL_UnloadObject(handle_);
            handle_ = nullptr;
        }
    }

    [[nodiscard]] stringra::Result<void*> FindSymbol(std::string_view name) override {
        const SDL_FunctionPointer symbol = SDL_LoadFunction(handle_, std::string(name).c_str());
        if (symbol == nullptr) {
            return stringra::MakeError(stringra::ErrorCode::NotFound,
                                 std::string("symbol not found: ") + std::string(name),
                                 path_);
        }
        return ToOpaquePointer(symbol);
    }

    [[nodiscard]] std::string_view GetPath() const override { return path_; }

private:
    SDL_SharedObject* handle_ = nullptr;
    std::string path_;
};

} // namespace

namespace stringra {

Result<std::unique_ptr<IDynamicLibrary>> LoadDynamicLibrary(const std::string& path) {
    if (path.empty()) {
        return MakeError(ErrorCode::InvalidArgument, "library path is empty");
    }

    SDL_SharedObject* handle = SDL_LoadObject(path.c_str());
    if (handle == nullptr) {
        return MakeError(ErrorCode::ModuleLoadError,
                         std::string("failed to load library: ") + SDL_GetError(), path);
    }

    std::unique_ptr<IDynamicLibrary> library =
        std::make_unique<SdlDynamicLibrary>(handle, path);
    return library;
}

} // namespace stringra
