// SPDX-License-Identifier: MIT
// Development host, not a test: opens a part of the game that no route reaches, with the rules of the player's game and no
// window, plays it with made-up buttons, and says whether the game went on. IB_COMPILED=1 is required: nothing is interpreted.
// The target is put in the memory of the game, so what comes out says that the code of that part is there and runs, not that
// the game can be finished. Pictures and lists are private data of the disc: only under tmp/.
//   TARGET  play      a new game, as it comes
//           scene:N   scene N of the game's table (0-38) in the place of the first one after the title
//           stage:N   a new game in stage N of the game's table of start places (0-5)
//           room:HEX  a new game in that room (the numbers of IB_ROOM in ib_dev_shots)
//           route     play IB_ROUTE from an installed data folder, until its end poll or FIELDS (hard limit).
//                     IB_FROM can name a session's inicio or fim. Only reads the two current .sav files.
//                     Reports scene, position and the first draw of each fixed label, without printing text.
//                     IB_BONUS_FIXTURE=1 supplies minimum progress in RAM at the title menu's X shortcut.
//                     With it, IB_BONUS_FEVER=1 crosses the meter's zero threshold once, at the bonus HUD draw.
//   EVENT   eN        starts event N of the game's table, by the game's own function, without its change of place
//           EN        the same with its change of place
//           fN, gN    starts story file N of the place, with its .EVE file or without one
// The run ends after FIELDS fields, or later, when the events are over.
// IB_ACTIVE=1 presses buttons during the events too. IB_WALK=1 walks further and leaves the menus alone. IB_WARP=N puts the player somewhere
// else up to N units from the way in each five seconds, to meet what waits there. IB_PICTURE_EVERY=N saves a picture (640x480 RGBA) each N fields,
// and with IB_PICTURE_RUN=R that one and the next, R fields in a row.
// IB_EDITION=original|remastered draws every picture as that edition starts with it, on the graphics card (IB_SOFTWARE=1: without
// it), and says how long the fields took, how many different pictures there were and how loud the sound was; the saved pictures
// are the ones of the window, and their size is in the name. IB_SIXTY=0|1 changes what the edition does with the pictures between
// two of the game, and IB_RATES=1 lists the different pictures of each second and why some are fewer. Measure with nothing else running.
// IB_QUALITY=SCALE,SAMPLES,ANISOTROPY,CONTACT changes the quality of that edition, as the settings of the game do (4,8,16,1: the highest).
// IB_EVERY_PASS=1 runs every pass of the loop in which the game waits for a field, instead of only counting the idle ones.
// IB_LANGUAGE=FOLDER plays with that language pack, and IB_OTHER_FILES=FOLDER with those files in the place of the ones of the disc;
// for both, GDI is the data folder of an installed game.
// usage: ib_dev_scenes GDI OUTPUT_DIR TARGET FIELDS SEED [EVENT...]
#include "compiled_inputs.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "ib/port/file_disc.hpp"
#include "ib/port/providers.hpp"
#include "ib/port/session.hpp"
#include "ib/game_settings.hpp"
#include "ib/game_text.hpp"
#include "ib/save_store.hpp"
#ifdef IB_HAS_VULKAN
#include "ib/vulkan_backend.hpp"
#endif
#include "system/pvr/pvr_render.hpp"
#include "system/pvr/wide_picture.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace ib;

namespace {
constexpr uint32_t kScene = 0x8c1a41ec, kSceneState = 0x8c1af634, kRoom = 0x8c1a3968, kPark = 0x10000;
constexpr uint32_t kStarts = 0x8c0bbd60, kStartSize = 32;
constexpr uint32_t kEvents = 0x8c0ab508, kEventSize = 60, kEventState = 0x8c1a41f8;
constexpr uint32_t kBusy = 0x8c1a41c4, kLocked = 0x8c1a41e8; // the starter refuses while one of them is set
constexpr uint32_t kFramePart = 0x8c068f1c, kStart = 0x8c04d38c, kBegin = 0x8c06b4d8;
constexpr uint32_t kPlayer = 0x8c1a4224; // the object of the player: X, Y and Z from byte 20
constexpr uint32_t kPanic = 0x8c010080, kOpen = 0x8c0d41ca;
constexpr uint32_t kBoot = 0x8c010000, kCameraText = 0x8c07f0f0, kBonusText = 0x8c097ac4;
constexpr uint32_t kBonusChoice = 0x8c070508, kBonusAccepted = 0x8c07051e, kProgress = 0x8c1a3930;
constexpr uint32_t kMenuController = 0x8c1a4db8;
constexpr uint32_t kBonusHudMeter = 0x8c098556, kBonusMeterOffset = 24;
constexpr uint32_t kBonusFeverLabel = 0x8c0a1bc8;

// The file inside a VMU and the number of Maple writes are different things.
unsigned cardFiles(const boot::VmuDevice& card) {
    unsigned count = 0;
    for (size_t p = 241 * 512; p < 254 * 512; p += 32)
        if (card.flash[p] == 0x33 || card.flash[p] == 0xcc) ++count;
    return count;
}

struct Sink final : port::FrameSink {
    fs::path out;
    std::string wanted;
    unsigned waited = 0;
    bool sized = false;
    uint64_t wide = 0, large = 0, shown = 0;
    uint64_t run = 0; // with it, the pictures saved are these many fields in a row, the first one numbered `number`
    uint64_t number = 0, left = 0;
    bool looks = false;
    uint64_t picture = 0; // what the last one looks like, with looks
    double lookMs = 0;    // the time that this takes
    void save(const std::string& name, const port::FrameView& f) {
        std::ofstream o(out / (name + ".rgba"), std::ios::binary | std::ios::trunc);
        o.write(reinterpret_cast<const char*>(f.rgba.data()), std::streamsize(f.rgba.size() * 4));
    }
    void present(const port::FrameView& f) override {
        const auto started = std::chrono::steady_clock::now();
        if (looks) {
            uint64_t h = f.rgba.empty() ? 0 : 1;
            for (size_t i = 0; i + 1 < f.rgba.size(); i += 2)
                h = (std::rotl(h, 27) ^ (uint64_t(f.rgba[i]) << 32 | f.rgba[i + 1])) * 0x9E3779B97F4A7C15ull;
            picture = h;
        }
        if (left && !f.rgba.empty()) {
            char name[64];
            std::snprintf(name, sizeof name, "%06llu_%dx%d", (unsigned long long)number++, f.width, f.height);
            save(name, f);
            --left;
        }
        lookMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        shown += !f.rgba.empty();
        wide += f.wide;
        large += f.height > 480;
        if (wanted.empty() || f.rgba.empty()) return;
        ++waited;
        if (wanted.starts_with("fever_")) save(wanted + "_" + std::to_string(waited), f);
        if (waited < 6) return; // the ones before can be black or show only one field of a transient label
        waited = 0;
        if (sized) wanted += "_" + std::to_string(f.width) + "x" + std::to_string(f.height);
        save(wanted, f);
        wanted.clear();
    }
};
struct Draws final : native::render::Backend {
    const Sink& sink;
    uint64_t drawn = 0;
    explicit Draws(const Sink& s) : sink(s) {}
    const char* name() const override { return "none"; }
    bool render(const native::render::RenderList& l, std::vector<uint32_t>& p) override {
        ++drawn;
        if (!sink.wanted.empty()) return false; // the software model draws it
        p.assign(size_t(l.frame.width) * l.frame.height, 0xff000000u);
        return true;
    }
};
struct Listening final : port::AudioSink {
    double sum = 0, second = 0;
    uint64_t samples = 0, clipped = 0, seconds = 0, silent = 0;
    void play(const port::AudioBlock& b) override {
        for (const int16_t v : b.stereo) {
            const double x = double(v) * v;
            sum += x;
            second += x;
            clipped += v == 32767 || v == -32768;
            if (++samples % 88200 == 0) { ++seconds; silent += second == 0; second = 0; }
        }
    }
};
}

int main(int argc, char** argv) {
    if (argc < 6 || !compiledRequested()) {
        std::cerr << "usage: IB_COMPILED=1 ib_dev_scenes GDI OUTPUT_DIR TARGET FIELDS SEED [EVENT...]\n";
        return 2;
    }
    const std::string target = argv[3];
    const uint64_t last = std::stoull(argv[4]);
    std::mt19937 random(unsigned(std::stoul(argv[5])));
    std::vector<std::string> events(argv + 6, argv + argc);
    const auto number = [&](int base) { return uint32_t(std::stoul(target.substr(target.find(':') + 1), nullptr, base)); };
    const bool active = std::getenv("IB_ACTIVE") != nullptr;
    const bool walk = std::getenv("IB_WALK") != nullptr;
    const char* everyText = std::getenv("IB_PICTURE_EVERY");
    const uint64_t every = everyText ? std::stoull(everyText) : 0;
    fs::create_directories(argv[2]);

    const bool scripted = target == "route";
    const bool bonusFixture = scripted && std::getenv("IB_BONUS_FIXTURE") != nullptr;
    const bool feverFixture = bonusFixture && std::getenv("IB_BONUS_FEVER") != nullptr;
    std::map<uint32_t, uint32_t> slotCrc;
    port::InputRoute route;
    if (scripted) {
        const char* path = std::getenv("IB_ROUTE");
        if (!path || !events.empty() || !last || std::getenv("IB_WARP") || std::getenv("IB_OTHER_FILES")) {
            std::cerr << "route requires IB_ROUTE, a field limit and no events, warp or file overrides\n";
            return 2;
        }
        route = port::readRoute(path);
        if (!route.end) { std::cerr << "route requires an end poll\n"; return 2; }
    }
    std::unique_ptr<port::DiscSource> opened_disc;
    const char* other = std::getenv("IB_OTHER_FILES");
    const char* language = std::getenv("IB_LANGUAGE");
    if (other || language || scripted) {
        const fs::path data = argv[1];
        auto tree = std::make_unique<port::FileTreeDisc>(data / "files", port::loadIndex(data / "disc.index"));
        std::map<std::string, std::vector<uint8_t>> files;
        if (language) {
            const auto packs = native::LanguagePacks::discover(fs::path(language).parent_path());
            const auto* pack = packs.find(native::languageOf(fs::path(language).filename().string()).value_or(native::Language::English));
            if (!pack) { std::cerr << "no such language pack\n"; return 2; }
            const auto texts = native::LanguageTexts::load(*pack, data / "files");
            auto made = native::TranslatedFiles::make(*pack, texts, data / "files");
            std::printf("language: %zu messages, %zu refused, %zu letters, %zu pages, %zu shared\n", made.shown, texts.refused + made.refused, made.letters, made.pages, made.shared);
            if (scripted && (!made.shown || texts.refused || made.refused || !texts.problems.empty() || !made.problems.empty())) {
                std::cerr << "incomplete language pack for route\n";
                return 2;
            }
            files = std::move(made.files);
        }
        if (other) for (const auto& f : fs::recursive_directory_iterator(other)) if (f.is_regular_file()) {
            std::ifstream in(f.path(), std::ios::binary);
            files[fs::relative(f.path(), other).generic_string()] = {std::istreambuf_iterator<char>(in), {}};
        }
        if (scripted) {
            // Compare each draw with the selected bytes, including an English run without a pack.
            const auto changed = files.find("1ST_READ.BIN");
            std::ifstream original(data / "files" / "1ST_READ.BIN", std::ios::binary);
            for (const auto& [offset, length] : native::kCompiledTextSlots) {
                std::vector<uint8_t> bytes(length);
                if (changed == files.end()) {
                    original.seekg(std::streamoff(offset));
                    if (!original.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(length))) return 2;
                } else {
                    if (changed->second.size() < offset + length) return 2;
                    std::copy_n(changed->second.data() + offset, length, bytes.data());
                }
                slotCrc.emplace(kBoot + uint32_t(offset), native::crc32(bytes));
            }
        }
        tree->replace(std::move(files));
        opened_disc = std::move(tree);
    } else opened_disc = std::make_unique<legacy::GdiDisc>(argv[1]);
    auto& disc = *opened_disc;
    port::FixedClock clock{2'400'000'000u};
    boot::VmuDevice card;
    boot::HybridMachine::Inputs in;
    if (const char* from = std::getenv("IB_FROM"); scripted && from) {
        // SaveStore::load can migrate legacy saves or fall back to a blank card. Neither is useful here.
        const auto read = [&](const char* name, uint32_t kind, std::vector<uint8_t>& data) {
            constexpr size_t size = 128 * 1024;
            native::SaveStore store(from, name, kind, size);
            std::ifstream source(store.current(), std::ios::binary | std::ios::ate);
            if (!source || source.tellg() != std::streamoff(size + 24)) return false;
            std::vector<uint8_t> bytes(size + 24);
            std::string why;
            source.seekg(0);
            return source.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size())) &&
                   store.decode(bytes, data, why);
        };
        if (!read("vmu_a1", 0x31554d56, card.flash) || !read("flash", 0x48534c46, in.flashImage)) {
            std::cerr << "IB_FROM requires both current save containers\n";
            return 2;
        }
        std::printf("start card=%08x flash=%08x files=%u\n", native::crc32(card.flash), native::crc32(in.flashImage), cardFiles(card));
    }
    in.disc = &disc;
    in.clock = &clock;
    in = withCompiledCode(in);
    in.strictContract = false;
    boot::HybridMachine m(in);
    const auto checkSlots = [&] {
        for (const auto& [offset, length] : native::kCompiledTextSlots) {
            const auto bytes = std::span<const uint8_t>(m.bus.ram).subspan(0x10000 + offset, length);
            if (native::crc32(bytes) != slotCrc.at(kBoot + uint32_t(offset)))
                throw std::runtime_error("fixed text in memory differs from the selected boot file");
        }
    };
    m.skipFlagWaits = !std::getenv("IB_EVERY_PASS");
    Sink sink;
    sink.out = argv[2];
    Draws draws(sink);
    m.bus.renderBackend = &draws;
    const char* edition = std::getenv("IB_EDITION");
    Listening sound;
#ifdef IB_HAS_VULKAN
    native::render::VulkanBackend card3d;
#endif
    native::render::Backend* shownBy = nullptr; // the player's; null: by software
    if (edition) { // as the game does with the settings that the edition starts with
        auto look = native::GameSettings::defaults(!std::strcmp(edition, "remastered") ? native::Edition::Remastered : native::Edition::Original);
#ifdef IB_HAS_VULKAN
        if (!std::getenv("IB_SOFTWARE")) {
            if (!card3d.available()) { std::cerr << "no Vulkan 1.3 card\n"; return 2; }
            shownBy = &card3d;
        }
#endif
        if (const char* q = std::getenv("IB_QUALITY")) {
            int contact = 0;
            if (std::sscanf(q, "%d,%d,%d,%d", &look.scale, &look.smoothing, &look.textureFilter, &contact) != 4) { std::cerr << "invalid IB_QUALITY\n"; return 2; }
            look.contactShadow = contact != 0;
        }
        sink.sized = sink.looks = true;
        m.bus.renderBackend = shownBy;
        m.bus.asyncRender = true;
        m.bus.renderScale = unsigned(look.scale);
        m.bus.renderSamples = unsigned(look.smoothing);
        m.bus.renderAnisotropy = unsigned(look.textureFilter);
        m.bus.renderContact = look.contactShadow;
        m.bus.renderSide = look.shape == native::GameSettings::Shape::Wide ? pvr::kWideSide : 0;
        const char* sixty = std::getenv("IB_SIXTY");
        m.bus.renderMiddle = sixty ? *sixty == '1' : look.sixty;
        m.aica.audio = &sound;
    }
    if (const char* run = std::getenv("IB_PICTURE_RUN")) sink.run = std::stoull(run);
    std::vector<double> times;
    uint64_t different = 0, seen = 0;
    std::vector<uint64_t> pictures; // different ones by then, at each field
    struct Why { std::array<uint64_t, 6> took{}; uint64_t between = 0, refused = 0; };
    std::vector<Why> whys; // the same for the pictures in between
    m.bus.vmu = &card;
    m.attachFrames(sink);
    m.ran.resize(image::wordCount);

    double waitFrom = 0, renderFrom = 0, soundFrom = 0; // host seconds before the target opened
    uint64_t field = 0, opened = 0, eventFrom = 0, idleFrom = 0, lastDraw = 0, drawnBefore = 0;
    bool inEvent = false;
    size_t next = 0;
    port::PadState held;
    uint64_t until = 0, reads = 0;
    port::FunctionPad pad([&] {
        if (scripted) return route.at(++reads);
        port::PadState s;
        if (!opened) { // leave the title
            ++reads;
            if (reads < 1700) { if (reads >= 128 && (reads - 128) % 150 < 4) s.buttons = port::PadStart; }
            else if (reads % 60 < 4) s.buttons = reads % 120 < 60 ? port::PadLeft : port::PadA; // a stage: the character, and yes
            return s;
        }
        if (field < opened + 60) return s;
        if (next < events.size() && !inEvent) return s;
        if (inEvent && !active) { // only to leave one that does not end
            if (field > eventFrom + 5400 && field / 30 % 2) s.buttons = field / 60 % 2 ? port::PadStart : port::PadA;
            return s;
        }
        if (field >= until) { // a direction for a while; buttons one time in two
            until = field + 10 + random() % (walk ? 200 : 80);
            held = {};
            held.stickX = uint8_t(random() % 4 ? random() % 256 : 128);
            held.stickY = uint8_t(random() % 4 ? random() % 256 : 128);
            static constexpr uint16_t kButtons[] = {port::PadA, port::PadA, port::PadA, port::PadB, port::PadX, port::PadY, port::PadUp, port::PadDown, port::PadLeft, port::PadRight};
            if (random() % 2) held.buttons = kButtons[random() % (walk ? 5 : std::size(kButtons))];
            if (!walk && random() % 250 == 0) held.buttons = port::PadStart;
            if (random() % 6 == 0) held.triggerR = 255;
            if (random() % 10 == 0) held.triggerL = 255;
        }
        s = held;
        if (field % 8 < 4) s.buttons = 0; // pressed again and again
        return s;
    });
    m.bus.pad = &pad;

    const char* warpText = std::getenv("IB_WARP");
    const int warp = warpText ? std::atoi(warpText) : 0;
    uint32_t warpRoom = 0xffffffff;
    uint64_t warpAt = 0;
    float way[3]{};
    std::map<uint32_t, uint64_t> scenes, rooms;
    std::set<std::string> files;
    std::string error;
    unsigned started = 0, refused = 0, finished = 0;
    bool playing = false;
    const auto word = [&](uint32_t a) { return m.bus.read32(a); };
    const auto go = [&] {
        if (scripted) return true;
        if (target.starts_with("scene:")) {
            if (word(kScene) != 4 || word(kSceneState) != 1) return false;
            m.bus.write32(kScene, number(10));
            return true;
        }
        if (target.starts_with("room:") && word(kRoom) == kPark) m.bus.write32(kRoom, number(16));
        return playing; // the game runs its rooms
    };
    const auto startEvent = [&] {
        const std::string e = events[next++];
        const uint32_t n = uint32_t(std::stoul(e.substr(1)));
        const uint32_t id = e[0] == 'f' || e[0] == 'g' ? 4 : n; // entry 4 names a file and nothing else
        const uint32_t at = kEvents + id * kEventSize;
        if (id != n || e[0] == 'f' || e[0] == 'g') {
            m.bus.write16(at + 44, uint16_t(n));
            m.bus.write16(at + 48, e[0] == 'f');
        }
        if (e[0] != 'E') m.bus.write32(at + 16, 0xffffffff);
        const auto before = m.state;
        m.bus.write32(kLocked, 0);
        m.state.r[4] = id;
        m.callGuest(kStart, kFramePart);
        const bool ok = m.state.r[0] == 0;
        if (ok) {
            m.state.r[4] = 1;
            m.callGuest(kBegin, kFramePart);
            ++started;
        } else ++refused;
        m.state = before;
        std::printf("event %s %s at field %llu room %x\n", e.c_str(), ok ? "started" : "refused", (unsigned long long)field, word(kRoom));
        if (ok) { inEvent = true; eventFrom = field; if (every) sink.wanted = target.substr(target.find(':') + 1) + "_" + e; }
    };
    const auto reportPosition = [&] {
        const uint32_t player = word(kPlayer);
        std::printf("poll=%llu scene=%u mode=%u room=%x reads=%llu writes=%llu", (unsigned long long)reads,
                    word(kScene), word(kSceneState), word(kRoom), (unsigned long long)card.blockReads, (unsigned long long)card.blockWrites);
        if (player >= 0x8c010000 && player <= 0x8cffffe0 && !(player & 3))
            std::printf(" x=%.2f z=%.2f", std::bit_cast<float>(word(player + 20)), std::bit_cast<float>(word(player + 28)));
        std::printf(" progress=%u event=%u\n", word(kProgress), word(kEventState));
    };
    std::set<uint32_t> labels;
    bool bonusChosen = false, bonusAccepted = false, feverSupplied = false;
    const auto begin = std::chrono::steady_clock::now();
    auto watch = [&, done = !target.starts_with("stage:")](uint32_t pc) mutable {
        if (pc == kPanic) throw std::runtime_error("the game stopped by itself (its own error screen)");
        if (scripted && pc == kBonusChoice && !std::exchange(bonusChosen, true)) {
            const uint32_t progress = word(kProgress);
            const uint32_t buttons = word(word(kMenuController) + 8);
            if (bonusFixture && progress == 0 && (buttons & port::PadX)) m.bus.write32(kProgress, 1);
            std::printf("menu item 2 poll=%llu progress=%u applied=%u buttons=%04x\n", (unsigned long long)reads,
                        progress, word(kProgress), buttons);
        }
        if (scripted && pc == kBonusAccepted && !std::exchange(bonusAccepted, true))
            std::printf("bonus branch poll=%llu\n", (unsigned long long)reads);
        if (feverFixture && bonusAccepted && pc == kBonusHudMeter && !std::exchange(feverSupplied, true)) {
            const uint32_t meter = m.state.r[14] + kBonusMeterOffset;
            const float before = std::bit_cast<float>(word(meter));
            if (before >= 0.f) m.bus.write32(meter, std::bit_cast<uint32_t>(-1.f));
            std::printf("bonus meter poll=%llu before=%.2f after=%.2f\n", (unsigned long long)reads,
                        before, std::bit_cast<float>(word(meter)));
        }
        if (scripted && (pc == kCameraText || pc == kBonusText)) {
            const uint32_t address = m.state.r[4];
            if (slotCrc.contains(address) && (pc == kCameraText) == (address < kBoot + 0x91b80) && labels.insert(address).second) {
                checkSlots();
                if (address == kBonusFeverLabel) {
                    sink.wanted = "fever_" + std::to_string(reads);
                    sink.waited = 0;
                } else if (!sink.wanted.starts_with("labels_") && !sink.wanted.starts_with("fever_")) {
                    sink.wanted = "labels_" + std::to_string(reads);
                    sink.waited = 0;
                }
                std::printf("draw=%08x slot=%08x crc=%08x field=%llu poll=%llu capture=%s\n", pc, address,
                            slotCrc.at(address), (unsigned long long)field, (unsigned long long)reads, sink.wanted.c_str());
            }
        }
        if (pc == kOpen) {
            std::string name;
            for (uint32_t a = m.state.r[4]; const char c = char(m.bus.read8(a)); ++a) name += c;
            if (files.insert(name).second && std::getenv("IB_FILES")) std::printf("open %s at field %llu\n", name.c_str(), (unsigned long long)field);
        }
        if (done || field < 600) return;
        done = true; // in the place of the park
        for (uint32_t k = 0; k < kStartSize; k += 4)
            m.bus.write32(kStarts + 6 * kStartSize + k, word(kStarts + number(10) * kStartSize + k));
    };
    try {
        if (scripted) checkSlots();
        while (scripted ? (field < last && reads < route.end)
                        : ((!opened && field < 4000) || (opened && (field < opened + last || ((next < events.size() || inEvent) && field < opened + last + 50000))))) {
            ++field;
            const auto fieldStart = std::chrono::steady_clock::now();
            sink.lookMs = 0;
            const bool waiting = !events.empty() && next < events.size();
            for (const uint64_t stop = m.bus.fields + 1; m.bus.fields < stop;) {
                playing = playing || (m.state.pc == kFramePart);
                if (opened && waiting && !inEvent && m.state.pc == kFramePart && field > opened + 300 && field > idleFrom + 120 &&
                    word(kEventState) == 0 && next < events.size() && (word(kBusy) == 0 || field > idleFrom + 900)) {
                    if (word(kBusy)) std::printf("the game was busy\n");
                    startEvent();
                }
                watch(m.state.pc); // not onBlock: the waits of the game are measured as the product runs them
                m.step();
            }
            if (opened && edition) {
                times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - fieldStart).count() - sink.lookMs);
                different += sink.picture != std::exchange(seen, sink.picture);
                pictures.push_back(different);
                whys.push_back({m.bus.pictureFields, m.bus.middles, m.bus.middlesRefused});
            }
            if (!opened && go()) {
                opened = field;
                waitFrom = m.bus.renderWaitSeconds;
                renderFrom = m.bus.renderSeconds;
                soundFrom = m.bus.soundSeconds;
            }
            if (const uint32_t o = warp && opened ? word(kPlayer) : 0; o >= 0x8c010000 && o < 0x8d000000 && !inEvent && word(kEventState) == 0) {
                if (warpRoom != word(kRoom)) {
                    warpRoom = word(kRoom);
                    warpAt = field + 300;
                    way[0] = way[1] = way[2] = 0;
                    std::printf("in room %x at field %llu\n", warpRoom, (unsigned long long)field);
                } else if (field + 180 == warpAt && !way[0] && !way[2]) for (int i = 0; i < 3; ++i) way[i] = std::bit_cast<float>(word(o + 20 + 4 * i));
                if (field >= warpAt && word(kBusy) == 0) {
                    warpAt = field + 300;
                    const auto near = [&](float v) { return v + float(int(random() % unsigned(2 * warp + 1)) - warp); };
                    m.bus.write32(o + 20, std::bit_cast<uint32_t>(near(way[0])));
                    m.bus.write32(o + 24, std::bit_cast<uint32_t>(way[1]));
                    m.bus.write32(o + 28, std::bit_cast<uint32_t>(near(way[2])));
                }
            }
            if (inEvent && word(kEventState) == 0) { inEvent = false; idleFrom = field; ++finished; }
            if (every && !opened && field % every == 0) sink.wanted = "before_" + std::to_string(field);
            if (opened) {
                if (scripted && field % 120 == 0) reportPosition();
                if (scenes[word(kScene)]++ == 0) std::printf("scene %u at field %llu room %x\n", word(kScene), (unsigned long long)field, word(kRoom));
                ++rooms[word(kRoom)];
                if (every && sink.run) {
                    if ((field - opened) % every == 0) { sink.number = field - opened; sink.left = sink.run; }
                } else if (every && (!scripted || sink.wanted.empty()) && (field - opened) % every == 0)
                    sink.wanted = scripted ? "poll_" + std::to_string(reads) : target.substr(target.find(':') + 1) + "_" + std::to_string(field - opened);
                if (const uint64_t now = m.bus.renders; now != drawnBefore) { drawnBefore = now; lastDraw = field; }
                if (field > lastDraw + 1800) throw std::runtime_error("nothing drawn for 30 seconds");
            }
        }
        if (!opened) error = "the target was not reached";
        if (scripted) {
            reportPosition();
            std::printf("end card=%08x files=%u labels=%zu bonusMenu=%d\n", native::crc32(card.flash), cardFiles(card), labels.size(), int(bonusChosen));
            if (reads < route.end) error = "route did not reach its end poll";
        }
    } catch (const std::exception& e) { error = m.describe(e); }
    size_t ran = 0;
    for (uint8_t r : m.ran) ran += r != 0;
    std::ofstream o(fs::path(argv[2]) / "ran.bin", std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(m.ran.data()), std::streamsize(m.ran.size()));
    std::printf("scenes");
    for (const auto& [s, n] : scenes) std::printf(" %u:%llu", s, (unsigned long long)n);
    std::printf("\nrooms");
    for (const auto& [s, n] : rooms) std::printf(" %x:%llu", s, (unsigned long long)n);
    std::printf("\n");
    for (const auto& a : m.outsideAccesses) std::printf("outside %08x %s %08x\n", a.block, a.access.writing ? "write" : "read", a.access.address);
    m.bus.finishRender();
    if (edition && !times.empty()) {
        double sum = 0, worst = 0; // worst: the slowest whole second
        size_t late = 0, slowSeconds = 0;
        for (size_t i = 0; i < times.size(); i += 60) {
            const size_t n = std::min<size_t>(60, times.size() - i);
            double s = 0;
            for (size_t k = i; k < i + n; ++k) { s += times[k]; late += times[k] > 16.683; }
            sum += s;
            worst = std::max(worst, s / double(n));
            slowSeconds += s / double(n) > 16.683;
        }
        std::vector<uint64_t> rate;
        for (size_t i = 60; i < pictures.size(); i += 60) rate.push_back(pictures[i] - pictures[i - 60]);
        if (std::getenv("IB_RATES")) {
            std::printf("rates");
            for (const auto r : rate) std::printf(" %llu", (unsigned long long)r);
            std::printf("\n");
            for (size_t s = 0; s < rate.size() && m.bus.renderMiddle; ++s) { // of the seconds below 57, why
                if (rate[s] >= 57) continue;
                const auto &a = whys[60 * s], &b = whys[60 * (s + 1)];
                std::printf("why second=%zu pictures=%llu between=%llu too_different=%llu of_1_field=%llu of_2=%llu of_3=%llu of_4=%llu of_5=%llu longer=%llu\n", s, (unsigned long long)rate[s],
                            (unsigned long long)(b.between - a.between), (unsigned long long)(b.refused - a.refused), (unsigned long long)(b.took[1] - a.took[1]),
                            (unsigned long long)(b.took[2] - a.took[2]), (unsigned long long)(b.took[3] - a.took[3]), (unsigned long long)(b.took[4] - a.took[4]),
                            (unsigned long long)(b.took[5] - a.took[5]), (unsigned long long)(b.took[0] - a.took[0]));
            }
        }
        const auto full = std::count_if(rate.begin(), rate.end(), [](uint64_t r) { return r >= 57; });
        std::sort(rate.begin(), rate.end());
        std::sort(times.begin(), times.end());
        std::printf("LOOK %s renderer=%s mean=%.2f p50=%.2f p95=%.2f p99=%.2f max=%.2f late=%zu worst_second=%.2f slow_seconds=%zu pictures_per_second=%llu/%llu/%llu at_60=%lld/%zu between=%llu "
                    "shown=%llu wide=%llu large=%llu sound_db=%.1f sound_seconds=%llu silent=%llu clipped=%llu\n",
                    edition, shownBy ? shownBy->name() : "software", sum / double(times.size()), times[times.size() / 2], times[times.size() * 95 / 100], times[times.size() * 99 / 100], times.back(), late, worst, slowSeconds,
                    (unsigned long long)(rate.empty() ? 0 : rate.front()), (unsigned long long)(rate.empty() ? 0 : rate[rate.size() / 2]),
                    (unsigned long long)(rate.empty() ? 0 : rate.back()), (long long)full, rate.size(), (unsigned long long)m.bus.middles, (unsigned long long)sink.shown, (unsigned long long)sink.wide, (unsigned long long)sink.large,
                    sound.samples && sound.sum > 0 ? 10 * std::log10(sound.sum / double(sound.samples) / (32768.0 * 32768.0)) : -99.0,
                    (unsigned long long)sound.seconds, (unsigned long long)sound.silent, (unsigned long long)sound.clipped);
        const double n = double(times.size());
        uint64_t h = 0xcbf29ce484222325ull; // equal in two programs that played the same game
        for (const auto* memory : {&m.bus.ram, &m.bus.soundRam}) for (const uint8_t b : *memory) h = (h ^ b) * 0x100000001b3ull;
        std::printf("TIME per_field_ms sound=%.2f waiting_for_a_picture=%.2f drawing=%.2f state=%016llx\n", (m.bus.soundSeconds - soundFrom) * 1000 / n,
                    (m.bus.renderWaitSeconds - waitFrom) * 1000 / n, (m.bus.renderSeconds - renderFrom) * 1000 / n, (unsigned long long)h);
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    std::printf("RESULT %s opened=%llu fields=%llu drawn=%llu events=%u finished=%u refused=%u left=%zu files=%zu blocks=%zu interpreted=%llu copied=%llu seconds=%.0f %s\n",
                target.c_str(), (unsigned long long)opened, (unsigned long long)(opened ? field - opened : 0), (unsigned long long)m.bus.renders, started,
                finished, refused, events.size() - next, files.size(), ran, (unsigned long long)m.interpreted, (unsigned long long)m.copiedBlocks, seconds,
                error.empty() ? "ok" : ("ERROR " + error).c_str());
    return error.empty() ? 0 : 1;
}
