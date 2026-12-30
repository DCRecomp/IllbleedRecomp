// SPDX-License-Identifier: MIT
#include "builder_core.hpp"
#include "install_package.hpp"
#include "portable_compiler.hpp"

#include <algorithm>
#include <iterator>
#include <regex>
#include <thread>
#include <utility>

#include "system/firmware/boot_firmware.hpp"
#include "system/firmware/disc_boot.hpp"
#include "legacy/disc/gdi_disc.hpp"
#include "ib/port/file_disc.hpp"
#include "ib/toml_text.hpp"
#include "util/hash.h"

#include <windows.h>

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace fs = std::filesystem;

namespace ib::builder {
namespace {
// Supported edition (config/illbleed_us.toml).
constexpr uint64_t kBootSize = 1390308;
constexpr const char* kBootSha256 = "af9686e11df9efc02bcf97b7e5e744a4d981cfebdab7e1fe8a0281396461cee7";
// IB15: the IP.BIN bootstrap and the sound driver (AMAZON/MANATEE.DRV) of the same edition are
// compiled at installation too.
constexpr const char* kIpSha256 = "5ee423b0dbf386da07c5c61081414551c619882bd7ae931a63904f4e99f2e0f2";
constexpr const char* kDriverSha256 = "2806d17567c54e7fa8c3e7e0c560b20635ecc4cedebd3c03511ffc9778419e30";

struct Failure : std::runtime_error { using std::runtime_error::runtime_error; };

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::string text(const fs::path& p) { return narrow(p.wstring()); }

fs::path exeDir() {
    wchar_t buffer[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, buffer, DWORD(std::size(buffer)));
    return fs::path(std::wstring(buffer, n)).parent_path();
}

std::wstring quote(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'"') out.append(slashes * 2 + 1, L'\\');
        else out.append(slashes, L'\\');
        slashes = 0;
        out.push_back(c);
    }
    out.append(slashes * 2, L'\\');
    return out + L"\"";
}

using Env = std::map<std::wstring, std::wstring>;

// Cancellation of the build in progress (one build per process at a time).
const std::atomic<bool>* activeCancel = nullptr;
bool cancelled() { return activeCancel && activeCancel->load(); }

// Runs a child process from a complete command line, streaming its output
// lines to the log. Returns the exit code.
int runLine(const std::wstring& line, const Env* env, const fs::path& cwd,
            const std::function<void(const std::string&)>& log, std::string* captured = nullptr) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) throw Failure("cannot create a pipe");
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    std::wstring block;
    if (env) {
        for (const auto& [k, v] : *env) block += k + L"=" + v + L'\0';
        block += L'\0';
    }
    PROCESS_INFORMATION pi{};
    std::wstring mutableLine = line;
    const std::wstring dir = cwd.wstring();
    const BOOL started = CreateProcessW(nullptr, mutableLine.data(), nullptr, nullptr, TRUE,
                                        CREATE_NO_WINDOW | (env ? CREATE_UNICODE_ENVIRONMENT : 0),
                                        env ? block.data() : nullptr, dir.empty() ? nullptr : dir.c_str(), &si, &pi);
    CloseHandle(writePipe);
    if (!started) {
        CloseHandle(readPipe);
        throw Failure("cannot start " + narrow(line));
    }
    // The tool and everything it starts (Ninja's compilers) share a job object:
    // cancelling terminates the whole tree.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
        AssignProcessToJobObject(job, pi.hProcess);
    }
    std::atomic<bool> finished{false};
    std::thread watcher([&] {
        while (!finished.load()) {
            if (cancelled()) {
                if (job) TerminateJobObject(job, 1);
                else TerminateProcess(pi.hProcess, 1);
                return;
            }
            Sleep(100);
        }
    });
    std::string pending;
    char buffer[4096];
    DWORD got = 0;
    while (ReadFile(readPipe, buffer, sizeof buffer, &got, nullptr) && got) {
        pending.append(buffer, got);
        if (captured) captured->append(buffer, got);
        size_t nl;
        while ((nl = pending.find('\n')) != std::string::npos) {
            std::string one = pending.substr(0, nl);
            if (!one.empty() && one.back() == '\r') one.pop_back();
            if (log) log(one);
            pending.erase(0, nl + 1);
        }
    }
    if (!pending.empty() && log) log(pending);
    CloseHandle(readPipe);
    WaitForSingleObject(pi.hProcess, INFINITE);
    finished = true;
    watcher.join();
    if (job) CloseHandle(job);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return int(code);
}

int run(const std::vector<std::wstring>& args, const Env* env, const fs::path& cwd,
        const std::function<void(const std::string&)>& log, std::string* captured = nullptr) {
    std::wstring line;
    for (const auto& a : args) line += (line.empty() ? L"" : L" ") + quote(a);
    return runLine(line, env, cwd, log, captured);
}

struct Toolchain { fs::path vsRoot, cmake, ninja, toolchainFile; Env env; };

// The Builder's own environment (the portable compiler needs no vcvars).
Env processEnvironment() {
    Env env;
    wchar_t* block = GetEnvironmentStringsW();
    for (const wchar_t* p = block; p && *p; p += wcslen(p) + 1) {
        const std::wstring entry = p;
        const size_t eq = entry.find(L'=', 1);
        if (eq != std::wstring::npos) env[entry.substr(0, eq)] = entry.substr(eq + 1);
    }
    if (block) FreeEnvironmentStringsW(block);
    return env;
}

Toolchain findToolchain(const std::function<void(const std::string&)>& log) {
    wchar_t programs[MAX_PATH];
    if (!GetEnvironmentVariableW(L"ProgramFiles(x86)", programs, MAX_PATH)) throw Failure("ProgramFiles(x86) is not set");
    const fs::path vswhere = fs::path(programs) / L"Microsoft Visual Studio" / L"Installer" / L"vswhere.exe";
    if (!fs::exists(vswhere))
        throw Failure("Visual Studio was not found. Install Visual Studio 2022 or newer (or Build Tools) with "
                      "the 'Desktop development with C++' workload.");
    std::string out;
    run({vswhere.wstring(), L"-latest", L"-products", L"*", L"-requires",
         L"Microsoft.VisualStudio.Component.VC.Tools.x86.x64", L"-property", L"installationPath"},
        nullptr, {}, nullptr, &out);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    if (out.empty()) throw Failure("Visual Studio has no x64 C++ compiler installed (component VC.Tools.x86.x64).");
    Toolchain t;
    t.vsRoot = fs::path(widen(out));
    const fs::path vcvars = t.vsRoot / L"VC" / L"Auxiliary" / L"Build" / L"vcvars64.bat";
    if (!fs::exists(vcvars)) throw Failure("vcvars64.bat not found in " + text(t.vsRoot));
    std::string envText;
    // cmd.exe has its own quoting: /s /c "<"script" >nul && set>".
    const int code = runLine(L"cmd.exe /d /s /c \"\"" + vcvars.wstring() + L"\" >nul && set\"", nullptr, {}, nullptr, &envText);
    if (code) throw Failure("vcvars64.bat failed");
    std::istringstream lines(envText);
    for (std::string l; std::getline(lines, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        const auto eq = l.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        t.env[widen(l.substr(0, eq))] = widen(l.substr(eq + 1));
    }
    const fs::path cmakeDir = t.vsRoot / L"Common7" / L"IDE" / L"CommonExtensions" / L"Microsoft" / L"CMake";
    t.cmake = cmakeDir / L"CMake" / L"bin" / L"cmake.exe";
    t.ninja = cmakeDir / L"Ninja" / L"ninja.exe";
    if (!fs::exists(t.cmake) || !fs::exists(t.ninja))
        throw Failure("CMake or Ninja missing from Visual Studio (component 'C++ CMake tools for Windows').");
    if (log) log("compiler: " + text(t.vsRoot) + " (MSVC " + narrow(t.env[L"VCToolsVersion"]) + ")");
    return t;
}

fs::path findTool(const fs::path& option, const wchar_t* envVar, const wchar_t* name) {
    if (!option.empty()) return option;
    wchar_t value[MAX_PATH * 2];
    if (envVar && GetEnvironmentVariableW(envVar, value, DWORD(std::size(value)))) return fs::path(value);
    const fs::path local = exeDir() / name;
    if (fs::exists(local)) return local;
    wchar_t found[MAX_PATH * 2];
    if (SearchPathW(nullptr, name, nullptr, DWORD(std::size(found)), found, nullptr)) return fs::path(found);
    return {};
}

// Copies a GDI and the track files it names into a new directory.
void copyGdi(const fs::path& gdi, const fs::path& dest) {
    std::ifstream in(gdi);
    unsigned count = 0;
    if (!(in >> count) || !count || count > 99) throw Failure("invalid GDI: " + text(gdi));
    fs::create_directories(dest);
    std::string rest;
    std::getline(in, rest);
    for (unsigned i = 0; i < count; ++i) {
        std::string line;
        if (!std::getline(in, line)) throw Failure("truncated GDI");
        std::istringstream fields(line);
        std::string number, lba, type, size, name;
        fields >> number >> lba >> type >> size;
        fields >> std::ws;
        if (fields.peek() == '"') { fields.get(); std::getline(fields, name, '"'); } else fields >> name;
        const fs::path track = gdi.parent_path() / fs::u8path(name);
        if (fs::u8path(name).has_parent_path() || !fs::exists(track)) throw Failure("missing track: " + name);
        fs::copy_file(track, dest / fs::u8path(name), fs::copy_options::overwrite_existing);
    }
    fs::copy_file(gdi, dest / L"disc.gdi", fs::copy_options::overwrite_existing);
}

std::vector<uint8_t> fileBytes(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
std::string sha256(const std::vector<uint8_t>& data) {
    bs::util::Sha256 h;
    h.update(data.data(), data.size());
    return h.hexdigest();
}

fs::path cacheDir(const fs::path& out) {
    wchar_t local[MAX_PATH];
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH)) throw Failure("LOCALAPPDATA is not set");
    const std::string where = text(fs::absolute(out));
    const std::string key = sha256(std::vector<uint8_t>(where.begin(), where.end()));
    return fs::path(local) / L"IllbleedRecomp" / L"build" / widen(key.substr(0, 16));
}
}

double stepShare(Step s) {
    switch (s) {
    case Step::Validate: return 0.00;
    case Step::Toolchain: return 0.02;
    case Step::Disc: return 0.05;
    case Step::Identity: return 0.10;
    case Step::Extract: return 0.12;
    case Step::Recompile: return 0.22;
    case Step::Configure: return 0.34;
    case Step::Compile: return 0.38;
    case Step::Package: return 0.92;
    case Step::Verify: return 0.93;
    case Step::Install: return 0.97;
    default: return 1.0;
    }
}

const char* stepName(Step s) {
    switch (s) {
    case Step::Validate: return "validate";
    case Step::Toolchain: return "toolchain";
    case Step::Disc: return "disc";
    case Step::Identity: return "identity";
    case Step::Extract: return "extract";
    case Step::Recompile: return "recompile";
    case Step::Configure: return "configure";
    case Step::Compile: return "compile";
    case Step::Package: return "package";
    case Step::Verify: return "verify";
    case Step::Install: return "install";
    default: return "done";
    }
}

native::Installation installationFor(const Request& request, const fs::path& installed) {
    auto chosen = native::Installation::load(installed);
    if (request.saves != Request::Saves::Keep) chosen.documents = request.saves == Request::Saves::Documents;
    if (request.edition != Request::Edition::Keep)
        chosen.edition = request.edition == Request::Edition::Remastered ? native::Edition::Remastered : native::Edition::Original;
    return chosen;
}

std::vector<native::LanguagePack> languagePacksFor(const fs::path& kitDir, const fs::path& installed) {
    auto packs = native::LanguagePacks::discover((kitDir.empty() ? exeDir() / L"kit" : kitDir) / L"mods-padrao").usable;
    for (auto& own : native::LanguagePacks::discover(installed / L"idiomas").usable)
        if (std::none_of(packs.begin(), packs.end(), [&](const auto& p) { return p.language == own.language; })) packs.push_back(std::move(own));
    std::sort(packs.begin(), packs.end(), [](const auto& a, const auto& b) { return a.language < b.language; });
    return packs;
}

native::Language defaultGameLanguage(uint16_t windowsUiLanguage, const std::vector<native::LanguagePack>& packs) {
    // Windows LANGID primary-language values from winnt.h; the low ten bits are stable across sublanguages.
    constexpr uint16_t kPrimaryMask = 0x03ff;
    constexpr std::pair<uint16_t, native::Language> kWindowsLanguages[] = {
        {0x16, native::Language::Portuguese}, {0x0a, native::Language::Spanish},
        {0x0c, native::Language::French}, {0x19, native::Language::Russian},
        {0x11, native::Language::Japanese}, {0x04, native::Language::Chinese},
    };
    for (const auto& [id, language] : kWindowsLanguages) {
        if ((windowsUiLanguage & kPrimaryMask) != id) continue;
        if (std::any_of(packs.begin(), packs.end(), [&](const auto& pack) { return pack.language == language; })) return language;
        break;
    }
    return native::Language::English;
}

std::optional<native::Language> installGameLanguage(std::optional<native::Language> chosen, bool update,
                                                    uint16_t windowsUiLanguage, const std::vector<native::LanguagePack>& packs) {
    if (chosen || update) return chosen;
    return defaultGameLanguage(windowsUiLanguage, packs);
}

void copyLanguagePacks(const fs::path& kitDir, const fs::path& stage, const std::function<void(const std::string&)>& log) {
    const auto found = native::LanguagePacks::discover(kitDir / L"mods-padrao");
    for (const auto& problem : found.problems) log("warning: " + problem);
    for (const auto& pack : found.usable) {
        const std::string tag = native::languageInfo(pack.language).tag;
        const fs::path to = stage / L"idiomas" / tag;
        std::error_code ec; // a language less does not keep the game from being installed
        fs::create_directories(to, ec);
        for (const wchar_t* name : {L"idioma.toml", L"textos.tsv"})
            if (!ec) fs::copy_file(pack.dir / name, to / name, fs::copy_options::overwrite_existing, ec);
        for (const wchar_t* name : {L"letras.bin", L"LICENCA-LETRAS.txt"}) // the letters that the game does not have
            if (!ec && fs::exists(pack.dir / name)) fs::copy_file(pack.dir / name, to / name, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            log("warning: language pack " + tag + " left out: " + ec.message());
            fs::remove_all(to, ec);
        } else log("language pack: " + tag + (pack.reviewed ? "" : " (not reviewed by a native speaker)"));
    }
}

bool chooseLanguage(const fs::path& installed, native::Language language) {
    const fs::path file = installed / L"configuracoes.toml", next = installed / L"configuracoes.toml.new";
    std::error_code ec;
    std::string settings;
    if (fs::exists(file, ec)) {
        std::ifstream in(file, std::ios::binary);
        settings.assign(std::istreambuf_iterator<char>(in), {});
        if (!in) return false;
    }
    const std::string tag = native::languageInfo(language).tag;
    {
        std::ofstream out(next, std::ios::binary | std::ios::trunc);
        out << native::withTomlValue(settings, "idioma", "jogo", '"' + tag + '"');
        out.close();
        if (!out) { fs::remove(next, ec); return false; }
    }
    fs::rename(next, file, ec);
    if (!ec) return true;
    std::error_code ignored;
    fs::remove(next, ignored);
    return false;
}

Result build(const Request& input, const Callbacks& cb) {
    Result result;
    // Child processes run in other folders: every input path becomes absolute.
    Request req = input;
    for (fs::path* p : {&req.disc, &req.outDir, &req.kitDir, &req.recomp, &req.chdman})
        if (!p->empty()) *p = fs::absolute(*p);
    const fs::path out = fs::absolute(req.outDir);
    const fs::path work = out / L".ib-build";
    std::ofstream logFile;
    Step current = Step::Validate;
    double shown = 0;
    auto progress = [&](double share) {
        if (share <= shown && share < 1) return;
        shown = std::min(share, 1.0);
        if (cb.progress) cb.progress(shown);
    };
    static const std::regex ninjaLine(R"(^\[(\d+)/(\d+)\])");
    auto log = [&](const std::string& line) {
        if (logFile) { logFile << line << '\n'; logFile.flush(); }
        if (cb.log) cb.log(line);
        std::smatch m;
        if (current == Step::Compile && std::regex_search(line, m, ninjaLine)) {
            const double done = std::stod(m[1].str()), total = std::max(1.0, std::stod(m[2].str()));
            progress(stepShare(Step::Compile) + (stepShare(Step::Package) - stepShare(Step::Compile)) * done / total);
        }
    };
    struct CancelScope {
        explicit CancelScope(const std::atomic<bool>* c) { activeCancel = c; }
        ~CancelScope() { activeCancel = nullptr; }
    } cancelScope(req.cancel);
    auto step = [&](Step s) {
        if (cancelled()) throw Failure("cancelled");
        current = s;
        log(std::string("== ") + stepName(s));
        if (cb.step) cb.step(s);
        progress(stepShare(s));
    };
    try {
        step(Step::Validate);
        if (!fs::is_regular_file(req.disc)) throw Failure("disc image not found: " + text(req.disc));
        std::wstring ext = req.disc.extension().wstring();
        for (auto& c : ext) c = wchar_t(towlower(c));
        if (ext != L".gdi" && ext != L".chd") throw Failure("unsupported disc format (use .gdi or .chd)");
        fs::create_directories(work);
        logFile.open(work / L"builder.log", std::ios::app);
        recoverInstallation(out / L"Illbleed", log);
        // Only the package's own folder or what the command line names: no folder of the PC that built the program.
        const fs::path kit = req.kitDir.empty() ? exeDir() / L"kit" : req.kitDir;
        if (!fs::exists(kit / L"CMakeLists.txt")) throw Failure("source kit not found: " + text(kit));
        const fs::path recomp = req.recomp.empty() ? exeDir() / L"ib-recomp.exe" : req.recomp;
        if (!fs::exists(recomp)) throw Failure("ib-recomp.exe not found");
        log("disc: " + text(req.disc));
        log("kit: " + text(kit));

        step(Step::Toolchain);
        Toolchain tc;
        if (req.portableCompiler) {
            // Zig, CMake and Ninja from the user cache (downloaded once, checked by SHA-256).
            const auto tools = portable::prepare(portable::defaultFolder(), log, [&](const std::vector<std::wstring>& args) {
                return run(args, nullptr, work, log);
            }, cancelled);
            tc.cmake = tools.cmake;
            tc.ninja = tools.ninja;
            tc.toolchainFile = tools.toolchainFile;
            tc.env = processEnvironment();
        } else {
            tc = findToolchain(log);
        }

        step(Step::Disc);
        const fs::path stage = work / L"stage";
        fs::remove_all(stage);
        const fs::path discDir = work / L"disc";
        fs::remove_all(discDir);
        if (ext == L".gdi") {
            copyGdi(req.disc, discDir);
        } else {
            const fs::path chdman = findTool(req.chdman, L"IB_CHDMAN", L"chdman.exe");
            if (chdman.empty()) throw Failure("chdman.exe is required for CHD images (set IB_CHDMAN or place it next to the Builder)");
            fs::create_directories(discDir);
            if (run({chdman.wstring(), L"extractcd", L"-i", req.disc.wstring(), L"-o", (discDir / L"disc.gdi").wstring()},
                    nullptr, discDir, log))
                throw Failure("chdman could not extract the CHD image");
        }

        step(Step::Identity);
        const auto boot = [&] {
            legacy::BootFirmware fw; // closes the track files before staging moves them
            legacy::mountGdi(fw, discDir / L"disc.gdi");
            return legacy::readDiscBoot(fw);
        }();
        const std::string digest = sha256(boot.bootFile);
        log("boot file " + boot.bootName + ": " + std::to_string(boot.bootFile.size()) + " bytes, sha256 " + digest);
        if (boot.bootFile.size() != kBootSize || digest != kBootSha256)
            throw Failure("this disc is not the supported Illbleed edition (USA, T46001N V1.002)");

        step(Step::Extract);
        {
            // The installation keeps the disc's files and a small index; the raw tracks stay in the work folder.
            ib::legacy::GdiDisc gdi(discDir / L"disc.gdi");
            const auto index = port::scanDisc(gdi);
            port::extractFiles(gdi, index, stage / L"data" / L"files");
            port::saveIndex(index, stage / L"data" / L"disc.index");
            log(std::to_string(index.files.size()) + " files extracted");
        }

        step(Step::Recompile);
        const fs::path cache = cacheDir(out);
        // The CMake cache belongs to one kit folder and one compiler: a new Recompiler
        // folder (an update) or the other compiler starts it again.
        {
            const std::string identity = "kit=" + text(kit) + "\ncompiler=" +
                                         (tc.toolchainFile.empty() ? text(tc.vsRoot) : text(tc.toolchainFile)) + "\n";
            std::string previous;
            if (std::ifstream stamp{cache / L"ib-cache-identity.txt", std::ios::binary})
                previous.assign(std::istreambuf_iterator<char>(stamp), std::istreambuf_iterator<char>());
            if (previous != identity && fs::exists(cache)) {
                log("build cache made for another kit or compiler: starting it again");
                std::error_code ec;
                fs::remove_all(cache, ec);
            }
            fs::create_directories(cache);
            std::ofstream(cache / L"ib-cache-identity.txt", std::ios::binary | std::ios::trunc) << identity;
        }
        // Inside the build folder CMake names the object files by a short relative path. Outside it the names carry
        // the whole path of the installation, and Microsoft's lib.exe cannot open them when it has an accent.
        const fs::path image = work / L"1ST_READ.BIN", generated = cache / L"generated";
        fs::remove_all(work / L"generated"); // where versions up to 0.15.0 kept it
        auto writeBytes = [](const fs::path& path, const std::vector<uint8_t>& bytes) {
            std::ofstream f(path, std::ios::binary | std::ios::trunc);
            f.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
            if (!f) throw Failure("cannot write " + text(path));
        };
        writeBytes(image, boot.bootFile);
        // IB15: the IP.BIN bootstrap and the sound driver are compiled as well.
        const fs::path ipImage = work / L"IP.BIN", driverImage = work / L"MANATEE.BIN";
        const std::string ipDigest = sha256(boot.ipBin);
        log("IP.BIN: " + std::to_string(boot.ipBin.size()) + " bytes, sha256 " + ipDigest);
        if (ipDigest != kIpSha256) throw Failure("unexpected IP.BIN for the supported edition");
        writeBytes(ipImage, boot.ipBin);
        {
            const fs::path driverFile = stage / L"data" / L"files" / L"AMAZON" / L"MANATEE.DRV";
            std::ifstream f(driverFile, std::ios::binary);
            const std::vector<uint8_t> driver((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            const std::string driverDigest = sha256(driver);
            log("sound driver AMAZON/MANATEE.DRV: " + std::to_string(driver.size()) + " bytes, sha256 " + driverDigest);
            // A 32-byte header ("SDRV"), then the ARM code loaded at the start of the sound RAM.
            if (driverDigest != kDriverSha256 || driver.size() <= 32 || std::memcmp(driver.data(), "SDRV", 4) != 0)
                throw Failure("unexpected sound driver for the supported edition");
            writeBytes(driverImage, std::vector<uint8_t>(driver.begin() + 32, driver.end()));
        }
        // Tables of the device accesses compiled as native service calls (no game data).
        const fs::path sitesMain = kit / L"config" / L"ib15_sites_main_us.tsv", sitesBoot = kit / L"config" / L"ib15_sites_boot_us.tsv";
        if (!fs::exists(sitesMain) || !fs::exists(sitesBoot)) throw Failure("native services tables not found in the kit");
        // The translator and the tables are part of the identity: a new one generates again.
        const std::string inputs = digest + " " + ipDigest + " " + kDriverSha256 + " " + sha256(fileBytes(recomp)) + " " +
                                   sha256(fileBytes(sitesMain)) + " " + sha256(fileBytes(sitesBoot));
        bool fresh = true;
        if (fs::exists(generated / L"input.sha256")) {
            std::ifstream f(generated / L"input.sha256");
            std::string old;
            std::getline(f, old);
            fresh = old != inputs || !fs::exists(generated / L"coverage.txt") ||
                    !fs::exists(generated / L"boot" / L"coverage.txt") || !fs::exists(generated / L"sound" / L"coverage.txt");
        }
        if (fresh) {
            fs::remove_all(generated);
            if (run({recomp.wstring(), L"--sites", sitesMain.wstring(), L"8c010000", image.wstring(), generated.wstring()},
                    nullptr, work, log))
                throw Failure("translation of the boot file failed");
            if (run({recomp.wstring(), L"--sites", sitesBoot.wstring(), L"8c008000", L"--namespace", L"ib::bootimage",
                     ipImage.wstring(), (generated / L"boot").wstring()}, nullptr, work, log))
                throw Failure("translation of the IP.BIN bootstrap failed");
            if (run({recomp.wstring(), L"--arm7", driverImage.wstring(), (generated / L"sound").wstring()}, nullptr, work, log))
                throw Failure("translation of the sound driver failed");
            std::ofstream(generated / L"input.sha256") << inputs << '\n';
        } else log("generated C++ is current");

        step(Step::Configure);
        // Vulkan renderer (IB13): always built (headers in the kit, vulkan-1.dll loaded at run
        // time); the game falls back to software and GDI on machines without a Vulkan driver.
        log("vulkan renderer: enabled (vulkan-1.dll at run time)");
        if (run({tc.cmake.wstring(), L"-S", kit.wstring(), L"-B", cache.wstring(), L"-G", L"Ninja",
                 L"-DCMAKE_MAKE_PROGRAM=" + tc.ninja.wstring(), L"-DCMAKE_BUILD_TYPE=Release",
                 L"-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded", L"-DBUILD_TESTS=OFF", L"-DBUILD_TESTING=OFF",
                 std::wstring(L"-DIB_ENABLE_VULKAN=ON"),
                 tc.toolchainFile.empty() ? std::wstring(L"-DIB_PORTABLE_COMPILER=OFF")
                                          : L"-DCMAKE_TOOLCHAIN_FILE=" + tc.toolchainFile.generic_wstring(),
                 L"-DIB_GENERATED_DIR=" + generated.wstring()}, &tc.env, cache, log))
            throw Failure("CMake configuration failed (see builder.log)");

        step(Step::Compile);
        if (run({tc.cmake.wstring(), L"--build", cache.wstring(), L"--target", L"Illbleed"}, &tc.env, cache, log))
            throw Failure("compilation failed (see builder.log)");

        step(Step::Package);
        fs::copy_file(cache / L"Illbleed.exe", stage / L"Illbleed.exe", fs::copy_options::overwrite_existing);
        {
            std::ofstream notes(stage / L"LEIA-ME.txt", std::ios::trunc);
            notes << "Illbleed Recompiled - instalado pelo Illbleed-Recompiler\n"
                     "Controles: Enter = Start, Z = A, X = B, A = X, S = Y, setas = analogico, I/J/K/L = direcional.\n"
                     "Esc, F1, F10 ou o botao Back do controle: configuracoes (video, som, controles) e sair.\n"
                     "Alt+Enter: tela cheia.\n"
                     "F5 grava um relatorio de problema (F5 de novo termina e salva em bugs\\); nada e enviado pela internet.\n"
                     "Som pelo dispositivo padrao do Windows; Illbleed.exe --mute desliga o som.\n"
                     "Campanha gravada: Jogar-e-Gravar-Campanha.cmd (leia GUIA-DA-PARTIDA.txt).\n"
                     "Os arquivos em data\\ vem do seu disco; nao distribua esta pasta.\n";
        }
        // IB16.4: the recorded campaign, one click away, and its guide.
        for (const wchar_t* name : {L"Jogar-e-Gravar-Campanha.cmd", L"GUIA-DA-PARTIDA.txt"})
            fs::copy_file(kit / L"tools" / L"dist" / name, stage / name, fs::copy_options::overwrite_existing);
        // Saves location and edition of this installation (read by Illbleed.exe at start). What was not
        // chosen in this run stays as installed.
        {
            const auto chosen = installationFor(req, out / L"Illbleed");
            std::ofstream place(stage / L"instalacao.toml", std::ios::trunc);
            place << chosen.text();
            place.close();
            if (!place) throw Failure("cannot write " + text(stage / L"instalacao.toml"));
            copyLanguagePacks(kit, stage, log);
            log(std::string("edition: ") + (chosen.edition == native::Edition::Remastered ? "remastered" : "original"));
        }

        step(Step::Verify);
        std::string verifyOut;
        if (run({(stage / L"Illbleed.exe").wstring(), L"--verify"}, nullptr, stage, log, &verifyOut) ||
            verifyOut.find("verify ok") == std::string::npos)
            throw Failure("the built game did not reach its first frame (see builder.log)");

        step(Step::Install);
        const fs::path dest = out / L"Illbleed";
        const bool update = fs::exists(dest / L"Illbleed.exe");
        installPackage(stage, dest, log);
        const auto installedLanguage = installGameLanguage(req.language, update, GetUserDefaultUILanguage(),
                                                           native::LanguagePacks::discover(dest / L"idiomas").usable);
        if (installedLanguage) {
            const std::string tag = native::languageInfo(*installedLanguage).tag;
            const bool there = *installedLanguage == native::Language::English ||
                               native::LanguagePacks::discover(dest / L"idiomas").find(*installedLanguage) != nullptr;
            if (!chooseLanguage(dest, *installedLanguage)) log("warning: the game language could not be written; choose it in the game's menu");
            else log("game language: " + tag + (there ? "" : " (warning: no usable pack for it, the game stays in English)"));
        }
        fs::remove_all(discDir); // raw tracks are no longer needed
        result.installed = dest / L"Illbleed.exe";
        step(Step::Done);
        log("installed: " + text(result.installed));
        result.ok = true;
    } catch (const std::exception& e) {
        result.cancelled = cancelled();
        result.error = result.cancelled ? "cancelled" : e.what();
        result.failedStep = current;
        log(std::string("error: ") + result.error);
    }
    return result;
}

} // namespace ib::builder
