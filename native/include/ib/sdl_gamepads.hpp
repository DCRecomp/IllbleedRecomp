// SPDX-License-Identifier: MIT
#pragma once
// SDL3 gamepads (IB10): opens every gamepad SDL reports, follows hot-plug
// events and exposes the active one (the most recently connected) as part of
// an InputSnapshot. When it disconnects, the previous one becomes active.
#include "ib/input_map.hpp"

#include <string>
#include <vector>

struct SDL_Gamepad;

namespace ib::native {

class SdlGamepads {
public:
    SdlGamepads();
    ~SdlGamepads();
    SdlGamepads(const SdlGamepads&) = delete;
    SdlGamepads& operator=(const SdlGamepads&) = delete;

    bool available() const { return ready_; }
    // Handles connection events. Each change appends a line to log.
    void pump(std::vector<std::string>* log = nullptr);
    void fill(InputSnapshot& snapshot) const;
    std::string activeName() const;
    size_t connected() const { return pads_.size(); }

private:
    struct Pad { unsigned id; SDL_Gamepad* handle; };
    std::vector<Pad> pads_; // connection order; the last one is active
    bool ready_ = false;
};

} // namespace ib::native
