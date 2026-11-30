// SPDX-License-Identifier: MIT
#include "ib/sdl_gamepads.hpp"

#include <SDL3/SDL.h>

#include <algorithm>

namespace ib::native {

SdlGamepads::SdlGamepads() {
    ready_ = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    if (!ready_) return;
    int count = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; ++i)
            if (SDL_Gamepad* g = SDL_OpenGamepad(ids[i])) pads_.push_back({ids[i], g});
        SDL_free(ids);
    }
}

SdlGamepads::~SdlGamepads() {
    for (auto& p : pads_) SDL_CloseGamepad(p.handle);
    if (ready_) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

void SdlGamepads::pump(std::vector<std::string>* log) {
    if (!ready_) return;
    SDL_PumpEvents();
    SDL_Event e;
    while (SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_EVENT_GAMEPAD_ADDED, SDL_EVENT_GAMEPAD_REMOVED) > 0) {
        if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
            const auto id = e.gdevice.which;
            if (std::any_of(pads_.begin(), pads_.end(), [&](const Pad& p) { return p.id == id; })) continue;
            if (SDL_Gamepad* g = SDL_OpenGamepad(id)) {
                pads_.push_back({id, g});
                if (log) log->push_back(std::string("connected: ") + (SDL_GetGamepadName(g) ? SDL_GetGamepadName(g) : "gamepad"));
            }
        } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
            const auto id = e.gdevice.which;
            const auto it = std::find_if(pads_.begin(), pads_.end(), [&](const Pad& p) { return p.id == id; });
            if (it == pads_.end()) continue;
            if (log) log->push_back("disconnected: " + std::string(SDL_GetGamepadName(it->handle) ? SDL_GetGamepadName(it->handle) : "gamepad"));
            SDL_CloseGamepad(it->handle);
            pads_.erase(it);
        }
    }
    SDL_UpdateGamepads();
}

void SdlGamepads::fill(InputSnapshot& s) const {
    s.gamepad = !pads_.empty();
    s.buttons.fill(false);
    s.axes.fill(0);
    if (pads_.empty()) return;
    SDL_Gamepad* g = pads_.back().handle;
    for (int b = 0; b < int(PadInput::ButtonCount); ++b) s.buttons[size_t(b)] = SDL_GetGamepadButton(g, SDL_GamepadButton(b));
    for (int a = 0; a < int(PadAxis::Count); ++a) s.axes[size_t(a)] = SDL_GetGamepadAxis(g, SDL_GamepadAxis(a));
}

std::string SdlGamepads::activeName() const {
    if (pads_.empty()) return {};
    const char* name = SDL_GetGamepadName(pads_.back().handle);
    return name ? name : "gamepad";
}

} // namespace ib::native
