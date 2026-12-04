#include "frontend/input_map.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "core/logger.hpp"
#include "frameworks/frameworks_core.hpp"

namespace cyport::lnx {
namespace {

namespace fw = cyport::frameworks;
constexpr const char* kTag = "CYP_INPUT";
constexpr float kDeadZone = 0.12f;  // radial, as the Android launcher (PhysicalGamepad.kt)

std::set<uint16_t> g_held_keys;

int button_bit(SDL_GameControllerButton b) {
    switch (b) {
        case SDL_CONTROLLER_BUTTON_A: return fw::kVgpA;
        case SDL_CONTROLLER_BUTTON_B: return fw::kVgpB;
        case SDL_CONTROLLER_BUTTON_X: return fw::kVgpX;
        case SDL_CONTROLLER_BUTTON_Y: return fw::kVgpY;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return fw::kVgpLeftShoulder;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return fw::kVgpRightShoulder;
        case SDL_CONTROLLER_BUTTON_LEFTSTICK: return fw::kVgpLeftThumbstickButton;
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK: return fw::kVgpRightThumbstickButton;
        case SDL_CONTROLLER_BUTTON_DPAD_UP: return fw::kVgpDpadUp;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return fw::kVgpDpadDown;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return fw::kVgpDpadLeft;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return fw::kVgpDpadRight;
        case SDL_CONTROLLER_BUTTON_START: return fw::kVgpMenu;
        case SDL_CONTROLLER_BUTTON_BACK: return fw::kVgpOptions;
        case SDL_CONTROLLER_BUTTON_GUIDE: return fw::kVgpHome;
        default: return -1;
    }
}

float axis_value(Sint16 v) { return v >= 0 ? v / 32767.0f : v / 32768.0f; }

void stick(float x, float y, float& ox, float& oy) {
    const float len = std::hypot(x, y);
    if (len < kDeadZone) {
        ox = oy = 0.0f;
        return;
    }
    const float k = std::min(1.0f, (len - kDeadZone) / (1.0f - kDeadZone)) / len;
    ox = std::clamp(x * k, -1.0f, 1.0f);
    oy = std::clamp(y * k, -1.0f, 1.0f);
}

void send_pad(const InputState& in) {
    fw::VirtualGamepadState st;
    st.buttons = in.buttons;
    st.lx = in.axes.lx;
    st.ly = in.axes.ly;
    st.rx = in.axes.rx;
    st.ry = in.axes.ry;
    st.lt = in.axes.lt;
    st.rt = in.axes.rt;
    fw::set_virtual_gamepad_state(st);
}

void read_axes(InputState& in, SDL_GameController* gc) {
    // SDL: +y down; GameController: +y up.
    stick(axis_value(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX)),
          -axis_value(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY)), in.axes.lx, in.axes.ly);
    stick(axis_value(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTX)),
          -axis_value(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTY)), in.axes.rx, in.axes.ry);
    in.axes.lt = std::clamp(axis_value(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT)), 0.0f, 1.0f);
    in.axes.rt = std::clamp(axis_value(SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT)), 0.0f, 1.0f);
}

void add_controller(InputState& in, int device_index) {
    if (!SDL_IsGameController(device_index)) return;
    SDL_GameController* gc = SDL_GameControllerOpen(device_index);
    if (!gc) return;
    const SDL_JoystickID id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gc));
    if (in.pads.count(id)) {
        SDL_GameControllerClose(gc);
        return;
    }
    in.pads[id] = gc;
    CYP_LOGI(kTag, "Controller connected: %s", SDL_GameControllerName(gc) ? SDL_GameControllerName(gc) : "?");
}

// SDL scancode -> macOS virtual key code (kVK_*, Carbon HIToolbox/Events.h). 0xFFFF = no key.
uint16_t mac_key(SDL_Scancode sc) {
    switch (sc) {
        case SDL_SCANCODE_A: return 0x00; case SDL_SCANCODE_S: return 0x01; case SDL_SCANCODE_D: return 0x02;
        case SDL_SCANCODE_F: return 0x03; case SDL_SCANCODE_H: return 0x04; case SDL_SCANCODE_G: return 0x05;
        case SDL_SCANCODE_Z: return 0x06; case SDL_SCANCODE_X: return 0x07; case SDL_SCANCODE_C: return 0x08;
        case SDL_SCANCODE_V: return 0x09; case SDL_SCANCODE_B: return 0x0B; case SDL_SCANCODE_Q: return 0x0C;
        case SDL_SCANCODE_W: return 0x0D; case SDL_SCANCODE_E: return 0x0E; case SDL_SCANCODE_R: return 0x0F;
        case SDL_SCANCODE_Y: return 0x10; case SDL_SCANCODE_T: return 0x11; case SDL_SCANCODE_1: return 0x12;
        case SDL_SCANCODE_2: return 0x13; case SDL_SCANCODE_3: return 0x14; case SDL_SCANCODE_4: return 0x15;
        case SDL_SCANCODE_6: return 0x16; case SDL_SCANCODE_5: return 0x17; case SDL_SCANCODE_EQUALS: return 0x18;
        case SDL_SCANCODE_9: return 0x19; case SDL_SCANCODE_7: return 0x1A; case SDL_SCANCODE_MINUS: return 0x1B;
        case SDL_SCANCODE_8: return 0x1C; case SDL_SCANCODE_0: return 0x1D;
        case SDL_SCANCODE_RIGHTBRACKET: return 0x1E; case SDL_SCANCODE_O: return 0x1F;
        case SDL_SCANCODE_U: return 0x20; case SDL_SCANCODE_LEFTBRACKET: return 0x21; case SDL_SCANCODE_I: return 0x22;
        case SDL_SCANCODE_P: return 0x23; case SDL_SCANCODE_RETURN: return 0x24; case SDL_SCANCODE_L: return 0x25;
        case SDL_SCANCODE_J: return 0x26; case SDL_SCANCODE_APOSTROPHE: return 0x27; case SDL_SCANCODE_K: return 0x28;
        case SDL_SCANCODE_SEMICOLON: return 0x29; case SDL_SCANCODE_BACKSLASH: return 0x2A;
        case SDL_SCANCODE_COMMA: return 0x2B; case SDL_SCANCODE_SLASH: return 0x2C; case SDL_SCANCODE_N: return 0x2D;
        case SDL_SCANCODE_M: return 0x2E; case SDL_SCANCODE_PERIOD: return 0x2F; case SDL_SCANCODE_TAB: return 0x30;
        case SDL_SCANCODE_SPACE: return 0x31; case SDL_SCANCODE_GRAVE: return 0x32;
        case SDL_SCANCODE_BACKSPACE: return 0x33; case SDL_SCANCODE_ESCAPE: return 0x35;
        case SDL_SCANCODE_RGUI: return 0x36; case SDL_SCANCODE_LGUI: return 0x37;
        case SDL_SCANCODE_LSHIFT: return 0x38; case SDL_SCANCODE_CAPSLOCK: return 0x39;
        case SDL_SCANCODE_LALT: return 0x3A; case SDL_SCANCODE_LCTRL: return 0x3B;
        case SDL_SCANCODE_RSHIFT: return 0x3C; case SDL_SCANCODE_RALT: return 0x3D;
        case SDL_SCANCODE_RCTRL: return 0x3E; case SDL_SCANCODE_KP_PERIOD: return 0x41;
        case SDL_SCANCODE_KP_MULTIPLY: return 0x43; case SDL_SCANCODE_KP_PLUS: return 0x45;
        case SDL_SCANCODE_NUMLOCKCLEAR: return 0x47; case SDL_SCANCODE_KP_DIVIDE: return 0x4B;
        case SDL_SCANCODE_KP_ENTER: return 0x4C; case SDL_SCANCODE_KP_MINUS: return 0x4E;
        case SDL_SCANCODE_KP_EQUALS: return 0x51; case SDL_SCANCODE_KP_0: return 0x52;
        case SDL_SCANCODE_KP_1: return 0x53; case SDL_SCANCODE_KP_2: return 0x54; case SDL_SCANCODE_KP_3: return 0x55;
        case SDL_SCANCODE_KP_4: return 0x56; case SDL_SCANCODE_KP_5: return 0x57; case SDL_SCANCODE_KP_6: return 0x58;
        case SDL_SCANCODE_KP_7: return 0x59; case SDL_SCANCODE_KP_8: return 0x5B; case SDL_SCANCODE_KP_9: return 0x5C;
        case SDL_SCANCODE_F5: return 0x60; case SDL_SCANCODE_F6: return 0x61; case SDL_SCANCODE_F7: return 0x62;
        case SDL_SCANCODE_F3: return 0x63; case SDL_SCANCODE_F8: return 0x64; case SDL_SCANCODE_F9: return 0x65;
        case SDL_SCANCODE_F11: return 0x67; case SDL_SCANCODE_F10: return 0x6D; case SDL_SCANCODE_F12: return 0x6F;
        case SDL_SCANCODE_HOME: return 0x73; case SDL_SCANCODE_PAGEUP: return 0x74;
        case SDL_SCANCODE_DELETE: return 0x75; case SDL_SCANCODE_F4: return 0x76; case SDL_SCANCODE_END: return 0x77;
        case SDL_SCANCODE_F2: return 0x78; case SDL_SCANCODE_PAGEDOWN: return 0x79; case SDL_SCANCODE_F1: return 0x7A;
        case SDL_SCANCODE_LEFT: return 0x7B; case SDL_SCANCODE_RIGHT: return 0x7C; case SDL_SCANCODE_DOWN: return 0x7D;
        case SDL_SCANCODE_UP: return 0x7E;
        default: return 0xFFFF;
    }
}

}  // namespace

void open_existing_controllers(InputState& in) {
    for (int i = 0; i < SDL_NumJoysticks(); ++i) add_controller(in, i);
}

InputAction handle_input_event(InputState& in, const SDL_Event& ev) {
    switch (ev.type) {
        case SDL_CONTROLLERDEVICEADDED:
            add_controller(in, ev.cdevice.which);
            break;
        case SDL_CONTROLLERDEVICEREMOVED: {
            auto it = in.pads.find(ev.cdevice.which);
            if (it != in.pads.end()) {
                SDL_GameControllerClose(it->second);
                in.pads.erase(it);
                in.buttons = 0;
                in.axes = PadAxes{};
                send_pad(in);
                CYP_LOGI(kTag, "Controller disconnected");
            }
            break;
        }
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP: {
            const int bit = button_bit(static_cast<SDL_GameControllerButton>(ev.cbutton.button));
            if (bit < 0) break;
            if (ev.type == SDL_CONTROLLERBUTTONDOWN) in.buttons |= 1u << bit;
            else in.buttons &= ~(1u << bit);
            send_pad(in);
            break;
        }
        case SDL_CONTROLLERAXISMOTION: {
            auto it = in.pads.find(ev.caxis.which);
            if (it == in.pads.end()) break;
            read_axes(in, it->second);
            send_pad(in);
            break;
        }
        case SDL_KEYDOWN:
        case SDL_KEYUP: {
            if (ev.key.repeat) break;
            const uint16_t k = mac_key(ev.key.keysym.scancode);
            if (k == 0xFFFF) break;
            const bool down = ev.type == SDL_KEYDOWN;
            if (down) g_held_keys.insert(k);
            else g_held_keys.erase(k);
            fw::push_key(k, down);
            break;
        }
        case SDL_MOUSEMOTION:
            if (in.relative_mouse) {
                fw::push_mouse_move_relative(static_cast<float>(ev.motion.xrel), static_cast<float>(ev.motion.yrel));
            } else {
                int w = 1, h = 1;
                SDL_GetWindowSize(in.window, &w, &h);
                fw::push_mouse_move_absolute(static_cast<float>(ev.motion.x) / std::max(1, w),
                                             static_cast<float>(ev.motion.y) / std::max(1, h));
            }
            break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP: {
            const int b = ev.button.button == SDL_BUTTON_LEFT    ? fw::kMouseLeft
                          : ev.button.button == SDL_BUTTON_RIGHT ? fw::kMouseRight
                                                                 : fw::kMouseOther;
            if (!in.relative_mouse && ev.type == SDL_MOUSEBUTTONDOWN) {
                int w = 1, h = 1;
                SDL_GetWindowSize(in.window, &w, &h);
                fw::push_mouse_move_absolute(static_cast<float>(ev.button.x) / std::max(1, w),
                                             static_cast<float>(ev.button.y) / std::max(1, h));
            }
            fw::push_mouse_button(b, ev.type == SDL_MOUSEBUTTONDOWN);
            break;
        }
        case SDL_MOUSEWHEEL:
            fw::push_mouse_scroll(ev.wheel.preciseX, ev.wheel.preciseY);
            break;
        default:
            break;
    }
    return InputAction::kNone;
}

void update_mouse_mode(InputState& in) {
    const int mode = fw::cursor_mode();
    if (mode == in.last_cursor_mode) return;
    in.last_cursor_mode = mode;
    const bool want_relative = mode == fw::kCursorLocked;
    if (want_relative != in.relative_mouse) {
        SDL_SetRelativeMouseMode(want_relative ? SDL_TRUE : SDL_FALSE);
        in.relative_mouse = want_relative;
    }
}

InputAction poll_hotkeys(InputState& in) {
    const uint32_t combo = (1u << fw::kVgpMenu) | (1u << fw::kVgpOptions);
    if ((in.buttons & combo) != combo) {
        in.quit_combo_since_ms = 0;
        return InputAction::kNone;
    }
    const uint64_t now = SDL_GetTicks64();
    if (in.quit_combo_since_ms == 0) {
        in.quit_combo_since_ms = now;
        return InputAction::kNone;
    }
    if (now - in.quit_combo_since_ms >= 1500) {
        CYP_LOGI(kTag, "Back + Start held: quitting");
        return InputAction::kQuit;
    }
    return InputAction::kNone;
}

void release_all(InputState& in) {
    in.buttons = 0;
    in.axes = PadAxes{};
    send_pad(in);
    for (uint16_t k : g_held_keys) fw::push_key(k, false);
    g_held_keys.clear();
}

}  // namespace cyport::lnx
