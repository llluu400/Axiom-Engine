#pragma once

#include "stringra/platform/Input.h"
#include "stringra/platform/Platform.h"
#include "stringra/platform/Window.h"

#include <SDL3/SDL.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace stringra::sdl3 {

class SdlPlatform;

class SdlWindow final : public IWindow {
public:
    explicit SdlWindow(SDL_Window* window);
    ~SdlWindow() override;

    SdlWindow(const SdlWindow&) = delete;
    SdlWindow& operator=(const SdlWindow&) = delete;

    [[nodiscard]] std::uint32_t GetWidth() const override;
    [[nodiscard]] std::uint32_t GetHeight() const override;
    [[nodiscard]] std::uint32_t GetPixelWidth() const override;
    [[nodiscard]] std::uint32_t GetPixelHeight() const override;
    [[nodiscard]] float GetDpiScale() const override;
    [[nodiscard]] bool IsMinimized() const override;
    [[nodiscard]] bool WantsClose() const override;

    void ClearCloseRequest() override { closeRequested_ = false; }

    void SetTitle(std::string_view title) override;
    [[nodiscard]] NativeWindowHandle GetNativeHandle() const override;

    void MarkCloseRequested() noexcept { closeRequested_ = true; }
    [[nodiscard]] SDL_Window* Handle() const noexcept { return window_; }

private:
    SDL_Window* window_ = nullptr;
    bool closeRequested_ = false;
};

class SdlInput final : public IInput {
public:
    void BeginFrame();
    void HandleKey(SDL_Scancode scancode, bool down, bool repeat);
    void HandleMouseButton(int sdlButton, bool down);
    void HandleMouseMotion(float x, float y, float dx, float dy);
    void HandleWheel(float deltaY);
    void HandleText(const char* text);
    void SetFocus(bool focused);

    [[nodiscard]] const InputState& GetState() const override { return state_; }
    [[nodiscard]] bool IsKeyDown(Key key) const override;
    [[nodiscard]] bool WasKeyPressed(Key key) const override;
    [[nodiscard]] bool WasKeyReleased(Key key) const override;
    [[nodiscard]] bool IsMouseDown(MouseButton button) const override;
    [[nodiscard]] bool WasMousePressed(MouseButton button) const override;
    [[nodiscard]] bool WasMouseReleased(MouseButton button) const override;
    [[nodiscard]] float GetScrollDelta() const override { return state_.scrollDeltaY; }
    [[nodiscard]] std::string_view GetTextInput() const override { return state_.textInput; }

    void SetRelativeMouseMode(bool enabled) override { relativeMouse_ = enabled; }
    [[nodiscard]] bool IsRelativeMouseMode() const noexcept { return relativeMouse_; }

private:
    InputState state_;
    bool relativeMouse_ = false;
};

class SdlPlatform final : public IPlatform {
public:
    SdlPlatform();
    ~SdlPlatform() override;

    SdlPlatform(const SdlPlatform&) = delete;
    SdlPlatform& operator=(const SdlPlatform&) = delete;

    Result<void> Initialize();

    Result<IWindow*> CreateWindow(const WindowDesc& desc) override;
    IInput& Input() override { return input_; }
    void PumpEvents() override;
    void SetEventCallback(NativeEventCallback callback) override {
        eventCallback_ = std::move(callback);
    }

    [[nodiscard]] double GetMonotonicSeconds() const override;
    [[nodiscard]] bool WantsQuit() const override { return quitRequested_; }
    [[nodiscard]] std::string_view GetName() const override { return "SDL3"; }

    std::vector<std::string> TakeDroppedFiles() override;
    void SetTextInputEnabled(bool enabled) override;
    void SetRelativeMouseMode(bool enabled) override;

private:
    [[nodiscard]] SdlWindow* FindWindow(SDL_WindowID id) const;

    SdlInput input_;
    std::vector<std::unique_ptr<SdlWindow>> windows_;
    std::unordered_map<SDL_WindowID, SdlWindow*> windowById_;
    std::vector<std::string> droppedFiles_;
    NativeEventCallback eventCallback_;
    bool initialized_ = false;
    bool quitRequested_ = false;
    bool textInputEnabled_ = false;
};

} // namespace stringra::sdl3
