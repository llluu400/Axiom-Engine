#include "SdlInternal.h"

namespace stringra::sdl3 {

SdlWindow::SdlWindow(SDL_Window* window) : window_(window) {}

SdlWindow::~SdlWindow() {
    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
}

std::uint32_t SdlWindow::GetWidth() const {
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window_, &width, &height);
    return static_cast<std::uint32_t>(width < 0 ? 0 : width);
}

std::uint32_t SdlWindow::GetHeight() const {
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window_, &width, &height);
    return static_cast<std::uint32_t>(height < 0 ? 0 : height);
}

std::uint32_t SdlWindow::GetPixelWidth() const {
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(window_, &width, &height);
    return static_cast<std::uint32_t>(width < 0 ? 0 : width);
}

std::uint32_t SdlWindow::GetPixelHeight() const {
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(window_, &width, &height);
    return static_cast<std::uint32_t>(height < 0 ? 0 : height);
}

float SdlWindow::GetDpiScale() const {
    const float scale = SDL_GetWindowDisplayScale(window_);
    return scale > 0.0f ? scale : 1.0f;
}

bool SdlWindow::IsMinimized() const {
    return (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) != 0;
}

bool SdlWindow::WantsClose() const {
    return closeRequested_;
}

void SdlWindow::SetTitle(std::string_view title) {
    SDL_SetWindowTitle(window_, std::string(title).c_str());
}

NativeWindowHandle SdlWindow::GetNativeHandle() const {
    NativeWindowHandle handle;
    handle.window = window_;
#if defined(_WIN32)
    handle.hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(window_),
                                         SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#endif
    return handle;
}

} // namespace stringra::sdl3
