// SPDX-License-Identifier: MIT
#include "ib/input_map.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace ib::native {
namespace {
constexpr const char* kActions[] = {"start", "a", "b", "x", "y", "up", "down", "left", "right",
                                    "stick_up", "stick_down", "stick_left", "stick_right", "trigger_l", "trigger_r"};
constexpr const char* kButtons[] = {"south", "east", "west", "north", "back", "guide", "start", "leftstick",
                                    "rightstick", "leftshoulder", "rightshoulder", "dpup", "dpdown", "dpleft", "dpright"};
constexpr const char* kAxes[] = {"leftx", "lefty", "rightx", "righty", "lefttrigger", "righttrigger"};
struct NamedKey { const char* name; uint16_t vk; };
constexpr NamedKey kKeys[] = {{"enter", 13}, {"escape", 27}, {"space", 32}, {"tab", 9}, {"shift", 16}, {"ctrl", 17},
                              {"left", 37}, {"up", 38}, {"right", 39}, {"down", 40}};

std::string lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
std::string trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

bool parseBinding(const std::string& text, Binding& out) {
    const auto colon = text.find(':');
    if (colon == std::string::npos) return false;
    const std::string kind = lower(trim(text.substr(0, colon))), value = trim(text.substr(colon + 1));
    if (kind == "key") {
        const std::string v = lower(value);
        for (const auto& k : kKeys) if (v == k.name) { out = {Binding::Kind::Key, k.vk}; return true; }
        if (value.size() == 1 && std::isalnum(static_cast<unsigned char>(value[0]))) {
            out = {Binding::Kind::Key, uint16_t(std::toupper(static_cast<unsigned char>(value[0])))};
            return true;
        }
        if (!value.empty() && std::all_of(value.begin(), value.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) {
            const int code = std::stoi(value);
            if (code > 0 && code < 256) { out = {Binding::Kind::Key, uint16_t(code)}; return true; }
        }
        return false;
    }
    if (kind == "button") {
        for (size_t i = 0; i < std::size(kButtons); ++i)
            if (lower(value) == kButtons[i]) { out = {Binding::Kind::Button, uint16_t(i)}; return true; }
        return false;
    }
    if (kind == "axis") {
        std::string v = lower(value);
        Binding::Kind k = Binding::Kind::AxisPositive;
        if (!v.empty() && (v.back() == '+' || v.back() == '-')) {
            if (v.back() == '-') k = Binding::Kind::AxisNegative;
            v.pop_back();
        }
        for (size_t i = 0; i < std::size(kAxes); ++i)
            if (v == kAxes[i]) { out = {k, uint16_t(i)}; return true; }
        return false;
    }
    return false;
}

std::string bindingText(const Binding& b) {
    switch (b.kind) {
    case Binding::Kind::Key:
        for (const auto& k : kKeys) if (k.vk == b.code) return std::string("key:") + k.name;
        if (std::isalnum(b.code)) return std::string("key:") + char(b.code);
        return "key:" + std::to_string(b.code);
    case Binding::Kind::Button: return std::string("button:") + kButtons[b.code];
    case Binding::Kind::AxisPositive: return std::string("axis:") + kAxes[b.code] + "+";
    default: return std::string("axis:") + kAxes[b.code] + "-";
    }
}

bool isTrigger(uint16_t axis) { return axis == uint16_t(PadAxis::LeftTrigger) || axis == uint16_t(PadAxis::RightTrigger); }
}

void HeldInputs::hold(const InputSnapshot& now) {
    keys_ = now.keys;
    buttons_ = now.buttons;
}

void HeldInputs::filter(InputSnapshot& in) {
    for (size_t i = 0; i < keys_.size(); ++i)
        if (keys_[i]) { keys_[i] = in.keys[i]; in.keys[i] = false; }
    for (size_t i = 0; i < buttons_.size(); ++i)
        if (buttons_[i]) { buttons_[i] = in.buttons[i]; in.buttons[i] = false; }
}

namespace {
struct FaceButton { Action action; PadInput standard, swapped; };
constexpr FaceButton kFaceButtons[] = {{Action::A, PadInput::South, PadInput::East}, {Action::B, PadInput::East, PadInput::South},
                                       {Action::X, PadInput::West, PadInput::North}, {Action::Y, PadInput::North, PadInput::West}};
}

ButtonLayout InputMap::buttonLayout() const {
    bool standard = true, swapped = true;
    for (const auto& face : kFaceButtons) {
        std::vector<Binding> pad;
        for (const auto& b : bindings(face.action)) if (b.kind != Binding::Kind::Key) pad.push_back(b);
        auto only = [&](PadInput p) { return pad.size() == 1 && pad[0] == Binding{Binding::Kind::Button, uint16_t(p)}; };
        standard = standard && only(face.standard);
        swapped = swapped && only(face.swapped);
    }
    return standard ? ButtonLayout::Standard : swapped ? ButtonLayout::Swapped : ButtonLayout::Custom;
}

void InputMap::setButtonLayout(ButtonLayout layout) {
    if (layout == ButtonLayout::Custom) return;
    for (const auto& face : kFaceButtons) {
        std::vector<Binding> next;
        for (const auto& b : bindings(face.action)) if (b.kind == Binding::Kind::Key) next.push_back(b);
        next.push_back({Binding::Kind::Button, uint16_t(layout == ButtonLayout::Standard ? face.standard : face.swapped)});
        bind(face.action, std::move(next));
    }
}

const char* actionName(Action a) { return kActions[size_t(a)]; }

InputMap InputMap::defaults() {
    using K = Binding::Kind;
    auto key = [](uint16_t vk) { return Binding{K::Key, vk}; };
    auto button = [](PadInput p) { return Binding{K::Button, uint16_t(p)}; };
    auto axis = [](PadAxis a, bool positive) { return Binding{positive ? K::AxisPositive : K::AxisNegative, uint16_t(a)}; };
    InputMap m;
    m.bind(Action::Start, {key(13), button(PadInput::Start)});
    m.bind(Action::A, {key('Z'), button(PadInput::South)});
    m.bind(Action::B, {key('X'), button(PadInput::East)});
    m.bind(Action::X, {key('A'), button(PadInput::West)});
    m.bind(Action::Y, {key('S'), button(PadInput::North)});
    m.bind(Action::Up, {key('I'), button(PadInput::DpadUp)});
    m.bind(Action::Down, {key('K'), button(PadInput::DpadDown)});
    m.bind(Action::Left, {key('J'), button(PadInput::DpadLeft)});
    m.bind(Action::Right, {key('L'), button(PadInput::DpadRight)});
    m.bind(Action::StickUp, {key(38), axis(PadAxis::LeftY, false)});
    m.bind(Action::StickDown, {key(40), axis(PadAxis::LeftY, true)});
    m.bind(Action::StickLeft, {key(37), axis(PadAxis::LeftX, false)});
    m.bind(Action::StickRight, {key(39), axis(PadAxis::LeftX, true)});
    m.bind(Action::TriggerL, {key('Q'), axis(PadAxis::LeftTrigger, true)});
    m.bind(Action::TriggerR, {key('E'), axis(PadAxis::RightTrigger, true)});
    return m;
}

bool InputMap::load(std::string_view text, std::string& error) {
    auto next = bindings_;
    std::istringstream lines{std::string(text)};
    int number = 0;
    for (std::string line; std::getline(lines, line);) {
        ++number;
        if (auto hash = line.find('#'); hash != std::string::npos) line.resize(hash);
        line = trim(line);
        if (line.empty()) continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) { error = "line " + std::to_string(number) + ": expected 'action = inputs'"; return false; }
        const std::string name = lower(trim(line.substr(0, eq)));
        const auto it = std::find_if(std::begin(kActions), std::end(kActions), [&](const char* a) { return name == a; });
        if (it == std::end(kActions)) { error = "line " + std::to_string(number) + ": unknown action '" + name + "'"; return false; }
        std::vector<Binding> list;
        std::istringstream items(line.substr(eq + 1));
        for (std::string item; std::getline(items, item, ',');) {
            item = trim(item);
            if (item.empty()) continue;
            Binding b;
            if (!parseBinding(item, b)) { error = "line " + std::to_string(number) + ": unknown input '" + item + "'"; return false; }
            list.push_back(b);
        }
        next[size_t(it - std::begin(kActions))] = std::move(list);
    }
    bindings_ = std::move(next);
    return true;
}

std::string InputMap::save() const {
    std::string out;
    for (size_t a = 0; a < size_t(Action::Count); ++a) {
        out += kActions[a];
        out += " = ";
        for (size_t i = 0; i < bindings_[a].size(); ++i) out += (i ? ", " : "") + bindingText(bindings_[a][i]);
        out += '\n';
    }
    return out;
}

port::PadState InputMap::map(const InputSnapshot& in, const DeadZones& zones) const {
    auto axisValue = [&](uint16_t axis) { return in.gamepad ? in.axes[axis] : int16_t(0); };
    auto digital = [&](Action a) {
        for (const auto& b : bindings_[size_t(a)]) {
            switch (b.kind) {
            case Binding::Kind::Key: if (in.keys[b.code & 255]) return true; break;
            case Binding::Kind::Button: if (in.gamepad && in.buttons[b.code]) return true; break;
            default: {
                const float limit = (isTrigger(b.code) ? zones.trigger : zones.stick) * 32767.f;
                const float v = axisValue(b.code);
                if (b.kind == Binding::Kind::AxisPositive ? v > limit : v < -limit) return true;
            }
            }
        }
        return false;
    };
    port::PadState st;
    const std::pair<Action, port::PadButton> buttons[] = {
        {Action::Start, port::PadStart}, {Action::A, port::PadA}, {Action::B, port::PadB}, {Action::X, port::PadX},
        {Action::Y, port::PadY}, {Action::Up, port::PadUp}, {Action::Down, port::PadDown},
        {Action::Left, port::PadLeft}, {Action::Right, port::PadRight}};
    for (const auto& [a, bit] : buttons) if (digital(a)) st.buttons |= bit;

    // Analog stick: the axes bound to the stick actions, with a radial dead zone.
    auto axisFor = [&](Action a) -> int {
        for (const auto& b : bindings_[size_t(a)])
            if (b.kind == Binding::Kind::AxisPositive || b.kind == Binding::Kind::AxisNegative) return b.code;
        return -1;
    };
    const int ax = axisFor(Action::StickRight) >= 0 ? axisFor(Action::StickRight) : axisFor(Action::StickLeft);
    const int ay = axisFor(Action::StickDown) >= 0 ? axisFor(Action::StickDown) : axisFor(Action::StickUp);
    float x = ax >= 0 ? axisValue(uint16_t(ax)) / 32767.f : 0.f, y = ay >= 0 ? axisValue(uint16_t(ay)) / 32767.f : 0.f;
    const float magnitude = std::sqrt(x * x + y * y);
    if (magnitude <= zones.stick) { x = y = 0; }
    else {
        const float scaled = std::min(1.f, (magnitude - zones.stick) / (1.f - zones.stick));
        x = x / magnitude * scaled;
        y = y / magnitude * scaled;
    }
    // -1 -> 0x00, 0 -> 0x80, +1 -> 0xff
    auto toByte = [](float v) { return uint8_t(std::clamp(int(std::floor((v + 1.f) * 127.5f + 0.5f)), 0, 255)); };
    st.stickX = toByte(std::clamp(x, -1.f, 1.f));
    st.stickY = toByte(std::clamp(y, -1.f, 1.f));
    auto keyOrButton = [&](Action a) {
        for (const auto& b : bindings_[size_t(a)])
            if ((b.kind == Binding::Kind::Key && in.keys[b.code & 255]) ||
                (b.kind == Binding::Kind::Button && in.gamepad && in.buttons[b.code])) return true;
        return false;
    };
    if (keyOrButton(Action::StickLeft)) st.stickX = 0x00;
    if (keyOrButton(Action::StickRight)) st.stickX = 0xff;
    if (keyOrButton(Action::StickUp)) st.stickY = 0x00;
    if (keyOrButton(Action::StickDown)) st.stickY = 0xff;

    // Triggers: analog travel beyond the threshold, or full when a key or button is bound.
    auto trigger = [&](Action a) -> uint8_t {
        if (keyOrButton(a)) return 0xff;
        for (const auto& b : bindings_[size_t(a)]) {
            if (b.kind != Binding::Kind::AxisPositive) continue;
            const float v = std::max(0.f, axisValue(b.code) / 32767.f);
            if (v <= zones.trigger) return 0;
            return uint8_t(std::lround(std::min(1.f, (v - zones.trigger) / (1.f - zones.trigger)) * 255.f));
        }
        return 0;
    };
    st.triggerL = trigger(Action::TriggerL);
    st.triggerR = trigger(Action::TriggerR);
    return st;
}

} // namespace ib::native
