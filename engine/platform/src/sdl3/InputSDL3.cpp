#include "SdlInternal.h"

namespace {

stringra::Key MapScancode(SDL_Scancode scancode) {
    switch (scancode) {
    case SDL_SCANCODE_A: return stringra::Key::A;
    case SDL_SCANCODE_B: return stringra::Key::B;
    case SDL_SCANCODE_C: return stringra::Key::C;
    case SDL_SCANCODE_D: return stringra::Key::D;
    case SDL_SCANCODE_E: return stringra::Key::E;
    case SDL_SCANCODE_F: return stringra::Key::F;
    case SDL_SCANCODE_G: return stringra::Key::G;
    case SDL_SCANCODE_H: return stringra::Key::H;
    case SDL_SCANCODE_I: return stringra::Key::I;
    case SDL_SCANCODE_J: return stringra::Key::J;
    case SDL_SCANCODE_K: return stringra::Key::K;
    case SDL_SCANCODE_L: return stringra::Key::L;
    case SDL_SCANCODE_M: return stringra::Key::M;
    case SDL_SCANCODE_N: return stringra::Key::N;
    case SDL_SCANCODE_O: return stringra::Key::O;
    case SDL_SCANCODE_P: return stringra::Key::P;
    case SDL_SCANCODE_Q: return stringra::Key::Q;
    case SDL_SCANCODE_R: return stringra::Key::R;
    case SDL_SCANCODE_S: return stringra::Key::S;
    case SDL_SCANCODE_T: return stringra::Key::T;
    case SDL_SCANCODE_U: return stringra::Key::U;
    case SDL_SCANCODE_V: return stringra::Key::V;
    case SDL_SCANCODE_W: return stringra::Key::W;
    case SDL_SCANCODE_X: return stringra::Key::X;
    case SDL_SCANCODE_Y: return stringra::Key::Y;
    case SDL_SCANCODE_Z: return stringra::Key::Z;

    case SDL_SCANCODE_0: return stringra::Key::Num0;
    case SDL_SCANCODE_1: return stringra::Key::Num1;
    case SDL_SCANCODE_2: return stringra::Key::Num2;
    case SDL_SCANCODE_3: return stringra::Key::Num3;
    case SDL_SCANCODE_4: return stringra::Key::Num4;
    case SDL_SCANCODE_5: return stringra::Key::Num5;
    case SDL_SCANCODE_6: return stringra::Key::Num6;
    case SDL_SCANCODE_7: return stringra::Key::Num7;
    case SDL_SCANCODE_8: return stringra::Key::Num8;
    case SDL_SCANCODE_9: return stringra::Key::Num9;

    case SDL_SCANCODE_F1: return stringra::Key::F1;
    case SDL_SCANCODE_F2: return stringra::Key::F2;
    case SDL_SCANCODE_F3: return stringra::Key::F3;
    case SDL_SCANCODE_F4: return stringra::Key::F4;
    case SDL_SCANCODE_F5: return stringra::Key::F5;
    case SDL_SCANCODE_F6: return stringra::Key::F6;
    case SDL_SCANCODE_F7: return stringra::Key::F7;
    case SDL_SCANCODE_F8: return stringra::Key::F8;
    case SDL_SCANCODE_F9: return stringra::Key::F9;
    case SDL_SCANCODE_F10: return stringra::Key::F10;
    case SDL_SCANCODE_F11: return stringra::Key::F11;
    case SDL_SCANCODE_F12: return stringra::Key::F12;

    case SDL_SCANCODE_ESCAPE: return stringra::Key::Escape;
    case SDL_SCANCODE_SPACE: return stringra::Key::Space;
    case SDL_SCANCODE_RETURN: return stringra::Key::Enter;
    case SDL_SCANCODE_TAB: return stringra::Key::Tab;
    case SDL_SCANCODE_BACKSPACE: return stringra::Key::Backspace;
    case SDL_SCANCODE_DELETE: return stringra::Key::Delete;
    case SDL_SCANCODE_INSERT: return stringra::Key::Insert;
    case SDL_SCANCODE_HOME: return stringra::Key::Home;
    case SDL_SCANCODE_END: return stringra::Key::End;
    case SDL_SCANCODE_PAGEUP: return stringra::Key::PageUp;
    case SDL_SCANCODE_PAGEDOWN: return stringra::Key::PageDown;
    case SDL_SCANCODE_LEFT: return stringra::Key::Left;
    case SDL_SCANCODE_RIGHT: return stringra::Key::Right;
    case SDL_SCANCODE_UP: return stringra::Key::Up;
    case SDL_SCANCODE_DOWN: return stringra::Key::Down;

    case SDL_SCANCODE_LSHIFT:
    case SDL_SCANCODE_RSHIFT: return stringra::Key::Shift;
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL: return stringra::Key::Ctrl;
    case SDL_SCANCODE_LALT:
    case SDL_SCANCODE_RALT: return stringra::Key::Alt;

    default: return stringra::Key::Unknown;
    }
}

stringra::MouseButton MapMouseButton(int sdlButton) {
    switch (sdlButton) {
    case SDL_BUTTON_LEFT: return stringra::MouseButton::Left;
    case SDL_BUTTON_RIGHT: return stringra::MouseButton::Right;
    case SDL_BUTTON_MIDDLE: return stringra::MouseButton::Middle;
    default: return stringra::MouseButton::Count;
    }
}

} // namespace

namespace stringra {

std::string_view ToString(Key key) {
    switch (key) {
    case Key::Unknown: return "Unknown";
    case Key::A: return "A";   case Key::B: return "B";   case Key::C: return "C";
    case Key::D: return "D";   case Key::E: return "E";   case Key::F: return "F";
    case Key::G: return "G";   case Key::H: return "H";   case Key::I: return "I";
    case Key::J: return "J";   case Key::K: return "K";   case Key::L: return "L";
    case Key::M: return "M";   case Key::N: return "N";   case Key::O: return "O";
    case Key::P: return "P";   case Key::Q: return "Q";   case Key::R: return "R";
    case Key::S: return "S";   case Key::T: return "T";   case Key::U: return "U";
    case Key::V: return "V";   case Key::W: return "W";   case Key::X: return "X";
    case Key::Y: return "Y";   case Key::Z: return "Z";
    case Key::Num0: return "0"; case Key::Num1: return "1"; case Key::Num2: return "2";
    case Key::Num3: return "3"; case Key::Num4: return "4"; case Key::Num5: return "5";
    case Key::Num6: return "6"; case Key::Num7: return "7"; case Key::Num8: return "8";
    case Key::Num9: return "9";
    case Key::F1: return "F1";   case Key::F2: return "F2";   case Key::F3: return "F3";
    case Key::F4: return "F4";   case Key::F5: return "F5";   case Key::F6: return "F6";
    case Key::F7: return "F7";   case Key::F8: return "F8";   case Key::F9: return "F9";
    case Key::F10: return "F10"; case Key::F11: return "F11"; case Key::F12: return "F12";
    case Key::Escape: return "Escape";
    case Key::Space: return "Space";
    case Key::Enter: return "Enter";
    case Key::Tab: return "Tab";
    case Key::Backspace: return "Backspace";
    case Key::Delete: return "Delete";
    case Key::Insert: return "Insert";
    case Key::Home: return "Home";
    case Key::End: return "End";
    case Key::PageUp: return "PageUp";
    case Key::PageDown: return "PageDown";
    case Key::Left: return "Left";
    case Key::Right: return "Right";
    case Key::Up: return "Up";
    case Key::Down: return "Down";
    case Key::Shift: return "Shift";
    case Key::Ctrl: return "Ctrl";
    case Key::Alt: return "Alt";
    case Key::Count: return "Unknown";
    }
    return "Unknown";
}

} // namespace stringra

namespace stringra::sdl3 {

void SdlInput::BeginFrame() {
    state_.keysPressed.fill(false);
    state_.keysReleased.fill(false);
    state_.mousePressed.fill(false);
    state_.mouseReleased.fill(false);
    state_.mouseDeltaX = 0.0f;
    state_.mouseDeltaY = 0.0f;
    state_.scrollDeltaY = 0.0f;
    state_.textInput.clear();
}

void SdlInput::HandleKey(SDL_Scancode scancode, bool down, bool repeat) {
    const Key key = MapScancode(scancode);
    if (key == Key::Unknown) {
        return;
    }

    const std::size_t index = static_cast<std::size_t>(key);
    if (down) {
        if (!state_.keysDown[index] && !repeat) {
            state_.keysPressed[index] = true;
        }
        state_.keysDown[index] = true;
    } else {
        if (state_.keysDown[index]) {
            state_.keysReleased[index] = true;
        }
        state_.keysDown[index] = false;
    }
}

void SdlInput::HandleMouseButton(int sdlButton, bool down) {
    const MouseButton button = MapMouseButton(sdlButton);
    if (button == MouseButton::Count) {
        return;
    }

    const std::size_t index = static_cast<std::size_t>(button);
    if (down) {
        if (!state_.mouseDown[index]) {
            state_.mousePressed[index] = true;
        }
        state_.mouseDown[index] = true;
    } else {
        if (state_.mouseDown[index]) {
            state_.mouseReleased[index] = true;
        }
        state_.mouseDown[index] = false;
    }
}

void SdlInput::HandleMouseMotion(float x, float y, float dx, float dy) {
    state_.mouseX = x;
    state_.mouseY = y;
    state_.mouseDeltaX += dx;
    state_.mouseDeltaY += dy;
}

void SdlInput::HandleWheel(float deltaY) {
    state_.scrollDeltaY += deltaY;
}

void SdlInput::HandleText(const char* text) {
    if (text != nullptr) {
        state_.textInput += text;
    }
}

void SdlInput::SetFocus(bool focused) {
    state_.hasFocus = focused;
    if (!focused) {
        // 失焦时清空按键状态，避免 Alt+Tab 后出现"卡键"。
        state_.keysDown.fill(false);
        state_.mouseDown.fill(false);
        state_.keysPressed.fill(false);
        state_.keysReleased.fill(false);
        state_.mousePressed.fill(false);
        state_.mouseReleased.fill(false);
    }
}

bool SdlInput::IsKeyDown(Key key) const {
    return state_.keysDown[static_cast<std::size_t>(key)];
}

bool SdlInput::WasKeyPressed(Key key) const {
    return state_.keysPressed[static_cast<std::size_t>(key)];
}

bool SdlInput::WasKeyReleased(Key key) const {
    return state_.keysReleased[static_cast<std::size_t>(key)];
}

bool SdlInput::IsMouseDown(MouseButton button) const {
    return state_.mouseDown[static_cast<std::size_t>(button)];
}

bool SdlInput::WasMousePressed(MouseButton button) const {
    return state_.mousePressed[static_cast<std::size_t>(button)];
}

bool SdlInput::WasMouseReleased(MouseButton button) const {
    return state_.mouseReleased[static_cast<std::size_t>(button)];
}

} // namespace stringra::sdl3
