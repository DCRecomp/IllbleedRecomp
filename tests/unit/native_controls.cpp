// SPDX-License-Identifier: MIT
// IB10: control matrix (keyboard and gamepad per action), dead zones,
// remapping and SDL3 gamepad connection, disconnection and reconnection.
#include "ib/input_map.hpp"
#include "ib/sdl_gamepads.hpp"

#include <SDL3/SDL.h>

#include <iostream>
#include <string>
#include <vector>

using namespace ib::native;
using ib::port::PadState;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}

struct Case { Action action; uint16_t key; PadInput button; int axis; bool positive; };

void testMatrix() {
    const InputMap map = InputMap::defaults();
    const Case cases[] = {
        {Action::Start, 13, PadInput::Start, -1, true},      {Action::A, 'Z', PadInput::South, -1, true},
        {Action::B, 'X', PadInput::East, -1, true},          {Action::X, 'A', PadInput::West, -1, true},
        {Action::Y, 'S', PadInput::North, -1, true},         {Action::Up, 'I', PadInput::DpadUp, -1, true},
        {Action::Down, 'K', PadInput::DpadDown, -1, true},   {Action::Left, 'J', PadInput::DpadLeft, -1, true},
        {Action::Right, 'L', PadInput::DpadRight, -1, true},
        {Action::StickUp, 38, PadInput::ButtonCount, int(PadAxis::LeftY), false},
        {Action::StickDown, 40, PadInput::ButtonCount, int(PadAxis::LeftY), true},
        {Action::StickLeft, 37, PadInput::ButtonCount, int(PadAxis::LeftX), false},
        {Action::StickRight, 39, PadInput::ButtonCount, int(PadAxis::LeftX), true},
        {Action::TriggerL, 'Q', PadInput::ButtonCount, int(PadAxis::LeftTrigger), true},
        {Action::TriggerR, 'E', PadInput::ButtonCount, int(PadAxis::RightTrigger), true},
    };
    auto expect = [](Action a, const PadState& s) {
        switch (a) {
        case Action::Start: return s.buttons == ib::port::PadStart;
        case Action::A: return s.buttons == ib::port::PadA;
        case Action::B: return s.buttons == ib::port::PadB;
        case Action::X: return s.buttons == ib::port::PadX;
        case Action::Y: return s.buttons == ib::port::PadY;
        case Action::Up: return s.buttons == ib::port::PadUp;
        case Action::Down: return s.buttons == ib::port::PadDown;
        case Action::Left: return s.buttons == ib::port::PadLeft;
        case Action::Right: return s.buttons == ib::port::PadRight;
        case Action::StickUp: return s.stickY == 0x00 && s.stickX == 0x80;
        case Action::StickDown: return s.stickY == 0xff && s.stickX == 0x80;
        case Action::StickLeft: return s.stickX == 0x00 && s.stickY == 0x80;
        case Action::StickRight: return s.stickX == 0xff && s.stickY == 0x80;
        case Action::TriggerL: return s.triggerL == 0xff && s.triggerR == 0;
        default: return s.triggerR == 0xff && s.triggerL == 0;
        }
    };
    check(map.map({}) == PadState{}, "idle snapshot");
    for (const auto& c : cases) {
        InputSnapshot k;
        k.keys[c.key] = true;
        check(expect(c.action, map.map(k)), std::string("keyboard ") + actionName(c.action));
        InputSnapshot g;
        g.gamepad = true;
        if (c.button != PadInput::ButtonCount) g.buttons[size_t(c.button)] = true;
        else g.axes[size_t(c.axis)] = c.positive ? 32767 : -32768;
        check(expect(c.action, map.map(g)), std::string("gamepad ") + actionName(c.action));
        // Gamepad inputs are ignored without an attached gamepad.
        g.gamepad = false;
        check(map.map(g) == PadState{}, std::string("detached gamepad ") + actionName(c.action));
    }
}

void testDeadZones() {
    const InputMap map = InputMap::defaults();
    InputSnapshot g;
    g.gamepad = true;
    g.axes[size_t(PadAxis::LeftX)] = int16_t(0.20f * 32767);
    check(map.map(g).stickX == 0x80, "stick inside the dead zone stays centred");
    g.axes[size_t(PadAxis::LeftX)] = int16_t(0.62f * 32767);
    const auto half = map.map(g).stickX;
    check(half > 0xb0 && half < 0xd0, "stick beyond the dead zone is rescaled (" + std::to_string(half) + ")");
    g.axes[size_t(PadAxis::LeftX)] = int16_t(0.18f * 32767);
    g.axes[size_t(PadAxis::LeftY)] = int16_t(0.18f * 32767); // radial magnitude 0.25 > 0.24
    const auto diag = map.map(g);
    check(diag.stickX > 0x80 && diag.stickX == diag.stickY && diag.stickX < 0x84, "radial dead zone on diagonals");
    InputSnapshot t;
    t.gamepad = true;
    t.axes[size_t(PadAxis::LeftTrigger)] = int16_t(0.10f * 32767);
    check(map.map(t).triggerL == 0, "trigger below the threshold");
    t.axes[size_t(PadAxis::LeftTrigger)] = 32767;
    check(map.map(t).triggerL == 0xff, "trigger at full travel");
    DeadZones none{0.f, 0.f};
    g.axes = {};
    g.axes[size_t(PadAxis::LeftX)] = int16_t(0.20f * 32767);
    check(map.map(g, none).stickX > 0x80, "dead zone is configurable");
}

void testRemap() {
    InputMap map = InputMap::defaults();
    std::string error;
    check(map.load("# swap\nstart = key:space, button:back\na = button:east\nstick_left = axis:rightx-\n", error),
          "remap loads: " + error);
    InputSnapshot k;
    k.keys[32] = true;
    check(map.map(k).buttons == ib::port::PadStart, "remapped start on space");
    k.keys[32] = false;
    k.keys[13] = true;
    check(map.map(k).buttons == 0, "old start binding removed");
    InputSnapshot g;
    g.gamepad = true;
    g.buttons[size_t(PadInput::East)] = true;
    check(map.map(g).buttons & ib::port::PadA, "remapped A on the east button");
    InputMap reloaded = InputMap::defaults();
    check(reloaded.load(map.save(), error) && reloaded.save() == map.save(), "bindings round trip through text");
    InputMap bad = InputMap::defaults();
    check(!bad.load("jump = key:space\n", error) && error.find("unknown action") != std::string::npos, "unknown action rejected");
    check(!bad.load("a = pedal:1\n", error) && error.find("unknown input") != std::string::npos, "unknown input rejected");
    check(bad.save() == InputMap::defaults().save(), "a failed load keeps the previous bindings");
}

SDL_JoystickID attachVirtual() {
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    // Every standard button and axis: joystick indices then match the gamepad layout.
    desc.button_mask = (1u << (SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1)) - 1;
    desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    desc.name = "IB10 virtual gamepad";
    return SDL_AttachVirtualJoystick(&desc);
}

void testSdlHotplug() {
    // Only the virtual gamepad of this test: a real one on this PC, in use or being switched on, is not part of it.
    for (const char* source : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_RAWINPUT, SDL_HINT_JOYSTICK_DIRECTINPUT,
                               SDL_HINT_JOYSTICK_WGI, SDL_HINT_JOYSTICK_GAMEINPUT, SDL_HINT_XINPUT_ENABLED})
        check(SDL_SetHintWithPriority(source, "0", SDL_HINT_OVERRIDE), std::string("cannot turn off ") + source);
    SdlGamepads pads;
    if (!pads.available()) { check(false, std::string("SDL gamepad subsystem: ") + SDL_GetError()); return; }
    const InputMap map = InputMap::defaults();
    std::vector<std::string> log;
    const size_t before = pads.connected();
    check(before == 0, "no real gamepad in the test: " + std::to_string(before));
    SDL_JoystickID id = attachVirtual();
    check(id != 0, "virtual gamepad attached");
    pads.pump(&log);
    check(pads.connected() == before + 1 && pads.activeName() == "IB10 virtual gamepad", "gamepad connection");
    SDL_Joystick* joy = SDL_OpenJoystick(id);
    SDL_SetJoystickVirtualButton(joy, SDL_GAMEPAD_BUTTON_SOUTH, true);
    SDL_SetJoystickVirtualAxis(joy, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    pads.pump();
    InputSnapshot s;
    pads.fill(s);
    auto st = map.map(s);
    check(st.buttons == ib::port::PadA && st.stickX == 0xff, "virtual gamepad input reaches the controller");
    SDL_CloseJoystick(joy);
    SDL_DetachVirtualJoystick(id);
    // The removal event can arrive a moment later under load: pump until it lands (bounded).
    for (int i = 0; i < 200 && pads.connected() != before; ++i) {
        pads.pump(&log);
        if (pads.connected() != before) SDL_Delay(1);
    }
    s = InputSnapshot{};
    pads.fill(s);
    check(pads.connected() == before && map.map(s) == PadState{} , "gamepad disconnection releases its inputs");
    id = attachVirtual();
    pads.pump(&log);
    joy = SDL_OpenJoystick(id);
    SDL_SetJoystickVirtualButton(joy, SDL_GAMEPAD_BUTTON_START, true);
    pads.pump();
    pads.fill(s);
    check(pads.connected() == before + 1 && map.map(s).buttons == ib::port::PadStart,
          "gamepad reconnection (connected " + std::to_string(pads.connected()) + ", buttons " +
              std::to_string(map.map(s).buttons) + ", start " + std::to_string(s.buttons[size_t(PadInput::Start)]) + ")");
    SDL_CloseJoystick(joy);
    SDL_DetachVirtualJoystick(id);
    pads.pump(&log);
    check(log.size() == 4, "connection log: " + std::to_string(log.size()) + " entries");
}
}

int main() {
    testMatrix();
    testDeadZones();
    testRemap();
    testSdlHotplug();
    if (failures) return 1;
    std::cout << "native controls ok\n";
}
