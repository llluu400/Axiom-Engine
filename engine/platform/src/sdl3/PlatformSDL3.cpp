#include "SdlInternal.h"

#include <algorithm>
#include <string>

namespace stringra::sdl3 {

SdlPlatform::SdlPlatform() = default;

SdlPlatform::~SdlPlatform() {
    windows_.clear();
    windowById_.clear();
    if (initialized_) {
        SDL_Quit();
        initialized_ = false;
    }
}

Result<void> SdlPlatform::Initialize() {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return MakeError(ErrorCode::IoError,
                         std::string("SDL_Init(SDL_INIT_VIDEO) failed: ") + SDL_GetError());
    }
    initialized_ = true;
    return {};
}

Result<IWindow*> SdlPlatform::CreateWindow(const WindowDesc& desc) {
    if (!initialized_) {
        return MakeError(ErrorCode::InvalidArgument, "platform is not initialized");
    }

    SDL_WindowFlags flags = 0;
    if (desc.resizable) {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (desc.highDpi) {
        flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
    }

    SDL_Window* window = SDL_CreateWindow(desc.title.c_str(),
                                          static_cast<int>(desc.width),
                                          static_cast<int>(desc.height), flags);
    if (window == nullptr) {
        return MakeError(ErrorCode::IoError,
                         std::string("SDL_CreateWindow failed: ") + SDL_GetError());
    }

    auto owned = std::make_unique<SdlWindow>(window);
    SdlWindow* raw = owned.get();
    windowById_[SDL_GetWindowID(window)] = raw;
    windows_.push_back(std::move(owned));

    if (textInputEnabled_) {
        (void)SDL_StartTextInput(window);
    }

    return static_cast<IWindow*>(raw);
}

SdlWindow* SdlPlatform::FindWindow(SDL_WindowID id) const {
    const auto it = windowById_.find(id);
    return it == windowById_.end() ? nullptr : it->second;
}

void SdlPlatform::PumpEvents() {
    input_.BeginFrame();
    droppedFiles_.clear();

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        // 先交给外部回调（ImGui 后端需要原始事件）
        if (eventCallback_) {
            eventCallback_(&event);
        }
        switch (event.type) {
        case SDL_EVENT_QUIT:
            quitRequested_ = true;
            break;

        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            if (SdlWindow* window = FindWindow(event.window.windowID)) {
                window->MarkCloseRequested();
            }
            break;

        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            input_.SetFocus(true);
            break;

        case SDL_EVENT_WINDOW_FOCUS_LOST:
            input_.SetFocus(false);
            break;

        case SDL_EVENT_KEY_DOWN:
            input_.HandleKey(event.key.scancode, true, event.key.repeat);
            break;

        case SDL_EVENT_KEY_UP:
            input_.HandleKey(event.key.scancode, false, false);
            break;

        case SDL_EVENT_MOUSE_MOTION:
            input_.HandleMouseMotion(event.motion.x, event.motion.y,
                                     event.motion.xrel, event.motion.yrel);
            break;

        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            input_.HandleMouseButton(event.button.button, true);
            break;

        case SDL_EVENT_MOUSE_BUTTON_UP:
            input_.HandleMouseButton(event.button.button, false);
            break;

        case SDL_EVENT_MOUSE_WHEEL:
            input_.HandleWheel(event.wheel.y);
            break;

        case SDL_EVENT_TEXT_INPUT:
            input_.HandleText(event.text.text);
            break;

        case SDL_EVENT_DROP_FILE:
            if (event.drop.data != nullptr) {
                droppedFiles_.emplace_back(event.drop.data);
            }
            break;

        default:
            break;
        }
    }
}

double SdlPlatform::GetMonotonicSeconds() const {
    static const double frequency =
        static_cast<double>(SDL_GetPerformanceFrequency());
    return static_cast<double>(SDL_GetPerformanceCounter()) / frequency;
}

std::vector<std::string> SdlPlatform::TakeDroppedFiles() {
    std::vector<std::string> result = std::move(droppedFiles_);
    droppedFiles_.clear();
    return result;
}

void SdlPlatform::SetTextInputEnabled(bool enabled) {
    textInputEnabled_ = enabled;
    for (auto& window : windows_) {
        if (enabled) {
            (void)SDL_StartTextInput(window->Handle());
        } else {
            (void)SDL_StopTextInput(window->Handle());
        }
    }
}

void SdlPlatform::SetRelativeMouseMode(bool enabled) {
    input_.SetRelativeMouseMode(enabled);
    for (auto& window : windows_) {
        (void)SDL_SetWindowRelativeMouseMode(window->Handle(), enabled);
    }
}

} // namespace stringra::sdl3

namespace stringra {

Result<std::unique_ptr<IPlatform>> CreatePlatform() {
    auto platform = std::make_unique<sdl3::SdlPlatform>();
    const Result<void> initialized = platform->Initialize();
    if (!initialized.ok()) {
        return initialized.error();
    }
    return std::unique_ptr<IPlatform>(std::move(platform));
}

std::string GetExecutableDirectory() {
    const char* base = SDL_GetBasePath();
    if (base == nullptr) {
        return {};
    }

    std::string result(base);
    while (!result.empty() && (result.back() == '/' || result.back() == '\\')) {
        result.pop_back();
    }
    std::replace(result.begin(), result.end(), '\\', '/');
    return result;
}

} // namespace stringra
