#include "ui/Input.hpp"

#include <algorithm>
#include <cstdlib>

namespace ui {

namespace {
constexpr int kStickDeadzone = 18000;
constexpr int kTriggerThreshold = 16000;
constexpr uint32_t kRepeatInitialDelayMs = 320;
constexpr uint32_t kRepeatIntervalMs = 75;

constexpr int kLogicalWidth = 1280;
constexpr int kLogicalHeight = 720;
constexpr int kTouchDragThresholdPx = 20;
constexpr int kTouchScrollStepPx = 46;

int clampCoord(float norm, int maxVal) {
    int v = static_cast<int>(norm * static_cast<float>(maxVal));
    if (v < 0) v = 0;
    if (v >= maxVal) v = maxVal - 1;
    return v;
}
} // namespace

Input::Input() = default;

Input::~Input() {
    for (SDL_GameController* gc : controllers_) {
        SDL_GameControllerClose(gc);
    }
    controllers_.clear();
}

void Input::openControllers() {
    const int numJoysticks = SDL_NumJoysticks();
    for (int i = 0; i < numJoysticks; ++i) {
        if (SDL_IsGameController(i)) {
            addController(i);
        }
    }
}

void Input::addController(int deviceIndex) {
    SDL_GameController* gc = SDL_GameControllerOpen(deviceIndex);
    if (!gc) {
        return;
    }
    const SDL_JoystickID id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gc));
    for (SDL_GameController* existing : controllers_) {
        if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(existing)) == id) {
            SDL_GameControllerClose(gc);
            return;
        }
    }
    controllers_.push_back(gc);
}

void Input::removeController(SDL_JoystickID instanceId) {
    auto it = std::remove_if(controllers_.begin(), controllers_.end(),
        [instanceId](SDL_GameController* gc) {
            if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gc)) == instanceId) {
                SDL_GameControllerClose(gc);
                return true;
            }
            return false;
        });
    controllers_.erase(it, controllers_.end());
}

void Input::updateRepeat(Button heldDir, uint32_t nowMs, std::vector<Button>& out) {
    if (heldDir == Button::None) {
        repeatDir_ = Button::None;
        return;
    }
    if (heldDir != repeatDir_) {
        repeatDir_ = heldDir;
        repeatNextMs_ = nowMs + kRepeatInitialDelayMs;
        return;
    }
    if (static_cast<int32_t>(nowMs - repeatNextMs_) >= 0) {
        out.push_back(heldDir);
        repeatNextMs_ = nowMs + kRepeatIntervalMs;
    }
}

InputEvents Input::poll() {
    InputEvents out;
    const uint32_t nowMs = SDL_GetTicks();

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
            case SDL_QUIT:
                out.quit = true;
                break;

            case SDL_APP_WILLENTERBACKGROUND:
                out.enteredBackground = true;
                dpadUp_ = dpadDown_ = dpadLeft_ = dpadRight_ = false;
                stickDirX_ = stickDirY_ = rstickDirY_ = 0;
                repeatDir_ = Button::None;
                touchActive_ = false;
                touchDragged_ = false;
                break;

            case SDL_APP_DIDENTERFOREGROUND:
                out.enteredForeground = true;
                break;

            case SDL_FINGERDOWN: {
                const int x = clampCoord(ev.tfinger.x, kLogicalWidth);
                const int y = clampCoord(ev.tfinger.y, kLogicalHeight);
                touchActive_ = true;
                touchDragged_ = false;
                touchStartX_ = x;
                touchStartY_ = y;
                touchLastX_ = x;
                touchLastY_ = y;
                touchAccumY_ = 0;
                break;
            }

            case SDL_FINGERMOTION: {
                if (!touchActive_) break;
                const int x = clampCoord(ev.tfinger.x, kLogicalWidth);
                const int y = clampCoord(ev.tfinger.y, kLogicalHeight);
                const int dy = y - touchLastY_;
                touchLastX_ = x;
                touchLastY_ = y;

                if (!touchDragged_) {
                    if (std::abs(x - touchStartX_) > kTouchDragThresholdPx ||
                        std::abs(y - touchStartY_) > kTouchDragThresholdPx) {
                        touchDragged_ = true;
                    }
                }
                if (touchDragged_) {
                    touchAccumY_ += dy;
                    while (touchAccumY_ <= -kTouchScrollStepPx) {
                        out.touchScrollRows += 1; // Arrastrar arriba = avanzar lista hacia abajo
                        touchAccumY_ += kTouchScrollStepPx;
                    }
                    while (touchAccumY_ >= kTouchScrollStepPx) {
                        out.touchScrollRows -= 1; // Arrastrar abajo = subir lista
                        touchAccumY_ -= kTouchScrollStepPx;
                    }
                }
                break;
            }

            case SDL_FINGERUP: {
                if (touchActive_ && !touchDragged_) {
                    const int x = clampCoord(ev.tfinger.x, kLogicalWidth);
                    const int y = clampCoord(ev.tfinger.y, kLogicalHeight);
                    out.taps.push_back(TouchTap{x, y});
                }
                touchActive_ = false;
                touchDragged_ = false;
                touchAccumY_ = 0;
                break;
            }

            case SDL_CONTROLLERDEVICEADDED:
                addController(ev.cdevice.which);
                break;

            case SDL_CONTROLLERDEVICEREMOVED:
                removeController(ev.cdevice.which);
                break;

            case SDL_CONTROLLERBUTTONDOWN:
                switch (ev.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_DPAD_UP:
                        dpadUp_ = true;
                        out.pressed.push_back(Button::Up);
                        repeatDir_ = Button::Up;
                        repeatNextMs_ = nowMs + kRepeatInitialDelayMs;
                        break;
                    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
                        dpadDown_ = true;
                        out.pressed.push_back(Button::Down);
                        repeatDir_ = Button::Down;
                        repeatNextMs_ = nowMs + kRepeatInitialDelayMs;
                        break;
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
                        dpadLeft_ = true;
                        out.pressed.push_back(Button::Left);
                        repeatDir_ = Button::Left;
                        repeatNextMs_ = nowMs + kRepeatInitialDelayMs;
                        break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
                        dpadRight_ = true;
                        out.pressed.push_back(Button::Right);
                        repeatDir_ = Button::Right;
                        repeatNextMs_ = nowMs + kRepeatInitialDelayMs;
                        break;
                    case SDL_CONTROLLER_BUTTON_A:              out.pressed.push_back(Button::A); break;
                    case SDL_CONTROLLER_BUTTON_B:              out.pressed.push_back(Button::B); break;
                    case SDL_CONTROLLER_BUTTON_X:              out.pressed.push_back(Button::X); break;
                    case SDL_CONTROLLER_BUTTON_Y:              out.pressed.push_back(Button::Y); break;
                    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:   out.pressed.push_back(Button::L); break;
                    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:  out.pressed.push_back(Button::R); break;
                    case SDL_CONTROLLER_BUTTON_START:          out.pressed.push_back(Button::Plus); break;
                    case SDL_CONTROLLER_BUTTON_BACK:           out.pressed.push_back(Button::Minus); break;
                    case SDL_CONTROLLER_BUTTON_RIGHTSTICK:     out.pressed.push_back(Button::RightStick); break;
                    default: break;
                }
                break;

            case SDL_CONTROLLERBUTTONUP:
                switch (ev.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_DPAD_UP:    dpadUp_ = false; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:  dpadDown_ = false; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  dpadLeft_ = false; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: dpadRight_ = false; break;
                    default: break;
                }
                break;

            case SDL_CONTROLLERAXISMOTION:
                if (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) {
                    const bool pressed = ev.caxis.value > kTriggerThreshold;
                    if (pressed && !zlHeld_) {
                        out.pressed.push_back(Button::ZL);
                    }
                    zlHeld_ = pressed;
                } else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
                    const bool pressed = ev.caxis.value > kTriggerThreshold;
                    if (pressed && !zrHeld_) {
                        out.pressed.push_back(Button::ZR);
                    }
                    zrHeld_ = pressed;
                } else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) {
                    int dir = 0;
                    if (ev.caxis.value < -kStickDeadzone) dir = -1;
                    else if (ev.caxis.value > kStickDeadzone) dir = 1;
                    if (dir != 0 && dir != stickDirY_) {
                        const Button b = (dir < 0) ? Button::Up : Button::Down;
                        out.pressed.push_back(b);
                        repeatDir_ = b;
                        repeatNextMs_ = nowMs + kRepeatInitialDelayMs;
                    }
                    stickDirY_ = dir;
                } else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) {
                    int dir = 0;
                    if (ev.caxis.value < -kStickDeadzone) dir = -1;
                    else if (ev.caxis.value > kStickDeadzone) dir = 1;
                    if (dir != 0 && dir != stickDirX_) {
                        const Button b = (dir < 0) ? Button::Left : Button::Right;
                        out.pressed.push_back(b);
                        repeatDir_ = b;
                        repeatNextMs_ = nowMs + kRepeatInitialDelayMs;
                    }
                    stickDirX_ = dir;
                } else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_RIGHTY) {
                    int dir = 0;
                    if (ev.caxis.value < -kStickDeadzone) dir = -1;
                    else if (ev.caxis.value > kStickDeadzone) dir = 1;
                    if (dir != 0 && dir != rstickDirY_) {
                        const Button b = (dir < 0) ? Button::PageUp : Button::PageDown;
                        out.pressed.push_back(b);
                        repeatDir_ = b;
                        repeatNextMs_ = nowMs + kRepeatInitialDelayMs;
                    }
                    rstickDirY_ = dir;
                }
                break;

            default:
                break;
        }
    }

    Button heldDir = Button::None;
    if (dpadUp_ || stickDirY_ < 0) heldDir = Button::Up;
    else if (dpadDown_ || stickDirY_ > 0) heldDir = Button::Down;
    else if (dpadLeft_ || stickDirX_ < 0) heldDir = Button::Left;
    else if (dpadRight_ || stickDirX_ > 0) heldDir = Button::Right;
    else if (rstickDirY_ < 0) heldDir = Button::PageUp;
    else if (rstickDirY_ > 0) heldDir = Button::PageDown;

    updateRepeat(heldDir, nowMs, out.pressed);
    return out;
}

const char* Input::buttonName(Button button) {
    switch (button) {
        case Button::Up:         return "Arriba";
        case Button::Down:       return "Abajo";
        case Button::Left:       return "Izquierda";
        case Button::Right:      return "Derecha";
        case Button::PageUp:     return "Pág. Arriba";
        case Button::PageDown:   return "Pág. Abajo";
        case Button::A:          return "A";
        case Button::B:          return "B";
        case Button::X:          return "X";
        case Button::Y:          return "Y";
        case Button::L:          return "L";
        case Button::R:          return "R";
        case Button::ZL:         return "ZL";
        case Button::ZR:         return "ZR";
        case Button::Plus:       return "+";
        case Button::Minus:      return "-";
        case Button::RightStick: return "RS";
        default:                 return "";
    }
}

} // namespace ui
