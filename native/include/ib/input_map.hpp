// SPDX-License-Identifier: MIT
#pragma once
// Controls (IB10): host input snapshots (keyboard keys and one gamepad in the
// SDL standard layout) mapped to the Dreamcast controller through remappable
// bindings, with a radial stick dead zone and a trigger threshold.
#include "ib/port/port.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ib::native {

enum class Action : uint8_t {
    Start, A, B, X, Y, Up, Down, Left, Right,
    StickUp, StickDown, StickLeft, StickRight, TriggerL, TriggerR, Count
};
const char* actionName(Action a);

// Gamepad inputs in the SDL standard layout (SDL_GamepadButton and SDL_GamepadAxis order).
enum class PadInput : uint8_t {
    South, East, West, North, Back, Guide, Start, LeftStick, RightStick, LeftShoulder, RightShoulder,
    DpadUp, DpadDown, DpadLeft, DpadRight, ButtonCount,
};
enum class PadAxis : uint8_t { LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger, Count };

struct Binding {
    enum class Kind : uint8_t { Key, Button, AxisPositive, AxisNegative } kind = Kind::Key;
    uint16_t code = 0; // virtual key, PadInput or PadAxis
    bool operator==(const Binding&) const = default;
};

struct InputSnapshot {
    std::array<bool, 256> keys{};                                  // host virtual-key codes
    bool gamepad = false;                                          // a gamepad is attached
    std::array<bool, size_t(PadInput::ButtonCount)> buttons{};
    std::array<int16_t, size_t(PadAxis::Count)> axes{};            // sticks -32768..32767, triggers 0..32767
};

// Inputs still pressed when the settings menu closes: the game sees them only
// after they are released, so the press that closed the menu is not also a command.
class HeldInputs {
public:
    void hold(const InputSnapshot& now);
    void filter(InputSnapshot& in);

private:
    std::array<bool, 256> keys_{};
    std::array<bool, size_t(PadInput::ButtonCount)> buttons_{};
};

// Face buttons of the gamepad: by position (A = bottom), or A/B and X/Y swapped.
enum class ButtonLayout : uint8_t { Standard, Swapped, Custom };

struct DeadZones {
    float stick = 0.24f;    // fraction of full deflection, radial
    float trigger = 0.12f;  // fraction of full travel
};

class InputMap {
public:
    // Keyboard: Enter, Z, X, A, S, arrows for the stick, I/J/K/L for the pad,
    // Q/E for the triggers. Gamepad: face buttons, Start, D-pad, left stick, triggers.
    static InputMap defaults();
    // Text bindings, one action per line: "start = key:13, button:start".
    // Unknown actions or inputs are errors; missing actions keep their bindings.
    bool load(std::string_view text, std::string& error);
    std::string save() const;
    const std::vector<Binding>& bindings(Action a) const { return bindings_[size_t(a)]; }
    void bind(Action a, std::vector<Binding> b) { bindings_[size_t(a)] = std::move(b); }

    ButtonLayout buttonLayout() const;
    // Replaces the gamepad inputs of A, B, X and Y; the keyboard keys stay. Custom changes nothing.
    void setButtonLayout(ButtonLayout layout);

    port::PadState map(const InputSnapshot& in, const DeadZones& zones = {}) const;

private:
    std::array<std::vector<Binding>, size_t(Action::Count)> bindings_;
};

} // namespace ib::native
