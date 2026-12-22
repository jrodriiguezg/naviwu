#pragma once

#include <SDL.h>
#include <cstdint>
#include <vector>

namespace ui {

enum class Button {
    None,
    Up,
    Down,
    Left,
    Right,
    PageUp,
    PageDown,
    A,
    B,
    X,
    Y,
    L,
    R,
    ZL,
    ZR,
    Plus,
    Minus,
    RightStick
};

struct TouchTap {
    int x = 0; // Coordenadas lógicas 1280x720
    int y = 0;
};

struct InputEvents {
    bool quit = false;
    bool enteredBackground = false;
    bool enteredForeground = false;
    std::vector<Button> pressed;
    std::vector<TouchTap> taps;
    int touchScrollRows = 0; // +1 bajar lista, -1 subir lista al arrastrar
};

class Input {
public:
    Input();
    ~Input();

    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    void openControllers();
    InputEvents poll();

    int connectedCount() const { return static_cast<int>(controllers_.size()); }
    static const char* buttonName(Button button);

private:
    void addController(int deviceIndex);
    void removeController(SDL_JoystickID instanceId);
    void updateRepeat(Button heldDir, uint32_t nowMs, std::vector<Button>& out);

    std::vector<SDL_GameController*> controllers_;
    bool zlHeld_ = false;
    bool zrHeld_ = false;

    bool dpadUp_ = false;
    bool dpadDown_ = false;
    bool dpadLeft_ = false;
    bool dpadRight_ = false;
    int stickDirX_ = 0;
    int stickDirY_ = 0;
    int rstickDirY_ = 0;

    Button repeatDir_ = Button::None;
    uint32_t repeatNextMs_ = 0;

    // Estado táctil del GamePad (SDL_FINGER*)
    bool touchActive_ = false;
    bool touchDragged_ = false;
    int touchStartX_ = 0;
    int touchStartY_ = 0;
    int touchAccumY_ = 0;
    int touchLastX_ = 0;
    int touchLastY_ = 0;
};

} // namespace ui
