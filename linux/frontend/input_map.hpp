// Controller / keyboard / mouse input of the Linux frontend -> the runtime's GCController and AppKit event emulation
// (runtime/frameworks/frameworks_core.hpp), the same entry points the Android launcher feeds.
#pragma once

#include <SDL2/SDL.h>

#include <cstdint>
#include <map>

namespace cyport::lnx {

enum class InputAction { kNone, kQuit };

struct PadAxes {
    float lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0;
};

struct InputState {
    SDL_Window* window = nullptr;
    std::map<SDL_JoystickID, SDL_GameController*> pads;
    uint32_t buttons = 0;
    PadAxes axes;
    bool relative_mouse = false;
    int last_cursor_mode = -1;
    uint64_t quit_combo_since_ms = 0;  // Back + Start held since (0 = not held)
};

void open_existing_controllers(InputState& in);
InputAction handle_input_event(InputState& in, const SDL_Event& ev);
// Follows what the game did with the cursor: locked (gameplay) = relative mouse, free (menus) = absolute.
void update_mouse_mode(InputState& in);
// Back + Start held for 1.5 s = quit (the pipeline cache is saved first).
InputAction poll_hotkeys(InputState& in);
// Neutral controller and no held keys / buttons (focus lost).
void release_all(InputState& in);

}  // namespace cyport::lnx
