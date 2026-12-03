#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace stringra {

// 使用物理键位（scancode）映射，保证 WASD 在不同键盘布局下位置一致。
enum class Key : std::uint16_t {
    Unknown = 0,

    A, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,

    Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,

    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,

    Escape, Space, Enter, Tab, Backspace, Delete, Insert,
    Home, End, PageUp, PageDown, Left, Right, Up, Down,

    Shift, Ctrl, Alt,

    Count,
};

enum class MouseButton : std::uint8_t {
    Left = 0,
    Right = 1,
    Middle = 2,
    Count,
};

inline constexpr std::size_t kKeyCount = static_cast<std::size_t>(Key::Count);
inline constexpr std::size_t kMouseButtonCount = static_cast<std::size_t>(MouseButton::Count);

struct InputState {
    std::array<bool, kKeyCount> keysDown{};
    std::array<bool, kKeyCount> keysPressed{};    // 本帧边沿
    std::array<bool, kKeyCount> keysReleased{};

    std::array<bool, kMouseButtonCount> mouseDown{};
    std::array<bool, kMouseButtonCount> mousePressed{};
    std::array<bool, kMouseButtonCount> mouseReleased{};

    float mouseX = 0.0f;
    float mouseY = 0.0f;
    float mouseDeltaX = 0.0f;
    float mouseDeltaY = 0.0f;
    float scrollDeltaY = 0.0f;

    std::string textInput;   // UTF-8，包含 IME 提交的文本
    bool hasFocus = false;
};

class IInput {
public:
    virtual ~IInput() = default;

    [[nodiscard]] virtual const InputState& GetState() const = 0;

    [[nodiscard]] virtual bool IsKeyDown(Key key) const = 0;
    [[nodiscard]] virtual bool WasKeyPressed(Key key) const = 0;
    [[nodiscard]] virtual bool WasKeyReleased(Key key) const = 0;

    [[nodiscard]] virtual bool IsMouseDown(MouseButton button) const = 0;
    [[nodiscard]] virtual bool WasMousePressed(MouseButton button) const = 0;
    [[nodiscard]] virtual bool WasMouseReleased(MouseButton button) const = 0;

    [[nodiscard]] virtual float GetScrollDelta() const = 0;
    [[nodiscard]] virtual std::string_view GetTextInput() const = 0;

    virtual void SetRelativeMouseMode(bool enabled) = 0;
};

// 调试/日志用。未知键返回 "Unknown"。
[[nodiscard]] std::string_view ToString(Key key);

} // namespace stringra
