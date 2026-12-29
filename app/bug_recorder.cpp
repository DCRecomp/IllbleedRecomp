// SPDX-License-Identifier: MIT
#include "bug_recorder.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <utility>

namespace fs = std::filesystem;

namespace ib::app {
namespace {

std::string utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring registryText(const std::wstring& key, const wchar_t* value) {
    wchar_t text[256] = {};
    DWORD bytes = sizeof text - sizeof(wchar_t);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), value, RRF_RT_REG_SZ, nullptr, text, &bytes) != ERROR_SUCCESS) return {};
    return text;
}
DWORD registryNumber(const std::wstring& key, const wchar_t* value) {
    DWORD number = 0, bytes = sizeof number;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), value, RRF_RT_REG_DWORD, nullptr, &number, &bytes) != ERROR_SUCCESS) return 0;
    return number;
}

std::wstring driverVersion(const std::wstring& device) {
    const std::wstring adapters = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}\\";
    for (int i = 0; i < 32; ++i) {
        wchar_t index[8];
        std::swprintf(index, 8, L"%04d", i);
        if (registryText(adapters + index, L"DriverDesc") == device) return registryText(adapters + index, L"DriverVersion");
    }
    return {};
}

uint64_t ticks(const FILETIME& t) { return uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime; }

const wchar_t* const kClass = L"IllbleedRecordingNotice";
constexpr const wchar_t* kTitle = L"Illbleed";

} // namespace

native::ReportLines systemInfo() {
    native::ReportLines out;
    // RtlGetVersion: the real version, without the compatibility answer of GetVersionEx.
    using GetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW version{sizeof(OSVERSIONINFOW)};
    if (const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
        const FARPROC address = GetProcAddress(ntdll, "RtlGetVersion");
        if (address) reinterpret_cast<GetVersionFn>(reinterpret_cast<void*>(address))(&version);
    }
    const std::wstring current = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    out.push_back({"windows", std::to_string(version.dwMajorVersion) + "." + std::to_string(version.dwMinorVersion) + "." +
                                  std::to_string(version.dwBuildNumber) + "." + std::to_string(registryNumber(current, L"UBR")) +
                                  " " + utf8(registryText(current, L"DisplayVersion"))});
    const std::wstring cpu = L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
    std::wstring cpuName = registryText(cpu, L"ProcessorNameString"); // padded with spaces
    while (!cpuName.empty() && cpuName.back() == L' ') cpuName.pop_back();
    out.push_back({"processador", utf8(cpuName) + " (" +
                                      std::to_string(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)) + " threads, " +
                                      std::to_string(registryNumber(cpu, L"~MHz")) + " MHz de base)"});
    MEMORYSTATUSEX memory{sizeof(MEMORYSTATUSEX)};
    GlobalMemoryStatusEx(&memory);
    out.push_back({"memoria", std::to_string(memory.ullTotalPhys >> 20) + " MB, livre " + std::to_string(memory.ullAvailPhys >> 20) + " MB"});
    std::vector<std::wstring> seen;
    DISPLAY_DEVICEW device{sizeof(DISPLAY_DEVICEW)};
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0); ++i, device.cb = sizeof device) {
        if (!(device.StateFlags & DISPLAY_DEVICE_ACTIVE)) continue;
        DEVMODEW mode{};
        mode.dmSize = sizeof mode;
        EnumDisplaySettingsW(device.DeviceName, ENUM_CURRENT_SETTINGS, &mode);
        out.push_back({device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE ? "monitor principal" : "monitor",
                       std::to_string(mode.dmPelsWidth) + "x" + std::to_string(mode.dmPelsHeight) + " " +
                           std::to_string(mode.dmDisplayFrequency) + " Hz"});
        const std::wstring name = device.DeviceString;
        if (std::find(seen.begin(), seen.end(), name) != seen.end()) continue;
        seen.push_back(name);
        out.push_back({"placa de video", utf8(name) + ", driver " + utf8(driverVersion(name))});
    }
    SYSTEM_POWER_STATUS power{};
    if (GetSystemPowerStatus(&power))
        out.push_back({"energia", std::string(power.ACLineStatus == 0 ? "bateria" : "tomada") +
                                      (power.SystemStatusFlag ? ", economia de bateria ligada" : "")});
    return out;
}

// ---- notice ----

RecordingNotice::~RecordingNotice() {
    if (window_ && IsWindow(window_)) DestroyWindow(window_);
}

void RecordingNotice::attach(HWND game, HINSTANCE instance) {
    game_ = game;
    WNDCLASSW cls{};
    cls.lpfnWndProc = proc;
    cls.hInstance = instance;
    cls.lpszClassName = kClass;
    RegisterClassW(&cls);
    window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kClass, L"", WS_POPUP,
                              0, 0, 10, 10, game, nullptr, instance, this);
    if (window_) SetLayeredWindowAttributes(window_, 0, look_.opacity, LWA_ALPHA);
}

void RecordingNotice::show(const std::wstring& text, bool recording, double seconds) {
    text_ = text;
    recording_ = recording;
    timed_ = seconds > 0;
    until_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(int64_t(seconds * 1000));
    if (!window_ || !IsWindow(window_)) return;
    last_ = {};
    place();
    ShowWindow(window_, SW_SHOWNOACTIVATE);
    InvalidateRect(window_, nullptr, TRUE);
}

void RecordingNotice::hide() {
    text_.clear();
    timed_ = false;
    if (window_ && IsWindow(window_)) ShowWindow(window_, SW_HIDE);
}

void RecordingNotice::keep(const std::wstring& text) {
    if (text == text_) update();
    else if (text.empty()) hide();
    else show(text, false);
}

void RecordingNotice::update() {
    if (text_.empty()) return;
    if (timed_ && std::chrono::steady_clock::now() >= until_) hide();
    else place();
}

static HFONT noticeFont(int height) {
    return CreateFontW(height, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
}
int RecordingNotice::height() const { return std::clamp(int(last_.bottom - last_.top) / look_.lines, 16, 48); }

void RecordingNotice::place() {
    if (!window_ || !IsWindow(window_)) return;
    RECT area{};
    GetClientRect(game_, &area);
    POINT origin{0, 0};
    ClientToScreen(game_, &origin);
    OffsetRect(&area, origin.x, origin.y);
    if (EqualRect(&area, &last_)) return;
    last_ = area;
    const int h = height();
    const HDC dc = GetDC(window_);
    const HFONT font = noticeFont(h);
    const HGDIOBJ old = SelectObject(dc, font);
    RECT text{0, 0, std::max<LONG>(area.right - area.left - 4 * h, 120), 0};
    DrawTextW(dc, text_.c_str(), int(text_.size()), &text, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
    DeleteObject(font);
    ReleaseDC(window_, dc);
    const int width = text.right + h + (recording_ ? h : 0), tall = text.bottom + h / 2;
    const int x = look_.corner == Look::Corner::TopLeft ? area.left + h / 2 : area.right - h / 2 - width;
    const int y = look_.corner == Look::Corner::BottomRight ? area.bottom - h / 2 - tall : area.top + h / 2;
    SetWindowPos(window_, nullptr, x, y, width, tall, SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(window_, nullptr, TRUE);
}

LRESULT CALLBACK RecordingNotice::proc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(window, GWLP_USERDATA, LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams));
    auto* self = reinterpret_cast<RecordingNotice*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (msg == WM_PAINT && self) {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window, &paint);
        RECT area{};
        GetClientRect(window, &area);
        const HBRUSH back = CreateSolidBrush(RGB(18, 18, 18));
        FillRect(dc, &area, back);
        DeleteObject(back);
        const int h = self->height();
        if (self->recording_) {
            const HBRUSH red = CreateSolidBrush(RGB(230, 40, 40));
            const HGDIOBJ oldBrush = SelectObject(dc, red), oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
            const int size = h * 3 / 5, y = h / 4 + (h - size) / 2;
            Ellipse(dc, h / 2, y, h / 2 + size, y + size);
            SelectObject(dc, oldBrush);
            SelectObject(dc, oldPen);
            DeleteObject(red);
        }
        const HFONT font = noticeFont(h);
        const HGDIOBJ old = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, self->look_.color);
        area.left += h / 2 + (self->recording_ ? h : 0);
        area.top += h / 4;
        DrawTextW(dc, self->text_.c_str(), int(self->text_.size()), &area, DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(font);
        EndPaint(window, &paint);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(window, msg, wParam, lParam);
}

// ---- recorder ----

BugRecorder::BugRecorder(fs::path gameDir, bool portuguese) : dir_(std::move(gameDir)), portuguese_(portuguese) {
    // Paths and names that error texts may contain, as the system writes them in
    // both encodings; the longest first.
    auto hide = [&](const std::wstring& from, const char* to) {
        if (from.size() < 3) return;
        private_.push_back({utf8(from), to});
        char local[1024];
        const int n = WideCharToMultiByte(CP_ACP, 0, from.data(), int(from.size()), local, sizeof local, nullptr, nullptr);
        if (n > 0 && std::string(local, size_t(n)) != private_.back().first) private_.push_back({std::string(local, size_t(n)), to});
    };
    auto environment = [](const wchar_t* name) {
        wchar_t text[1024];
        const DWORD n = GetEnvironmentVariableW(name, text, 1024);
        return n && n < 1024 ? std::wstring(text, n) : std::wstring();
    };
    hide(dir_.wstring(), "<jogo>");
    hide(environment(L"USERPROFILE"), "<pasta do usuario>");
    hide(environment(L"USERNAME"), "<usuario>");
    hide(environment(L"COMPUTERNAME"), "<computador>");
}

std::string BugRecorder::clean(const std::string& text) const {
    std::string out = native::hidePrivate(text, private_);
    for (char& c : out) if (static_cast<unsigned char>(c) >= 0x80) c = '?'; // unknown encoding
    return out;
}

port::DiscSource& BugRecorder::meter(port::DiscSource& disc) {
    disc_ = std::make_unique<native::MeteredDisc>(disc);
    return *disc_;
}

void BugRecorder::error(const std::string& text) {
    const std::string shown = clean(text);
    recording_.note(us(Clock::now()), shown);
    if (log_) log_(shown);
}

BugRecorder::Load BugRecorder::load() {
    FILETIME idle{}, kernel{}, user{}, created{}, ended{}, ownKernel{}, ownUser{};
    GetSystemTimes(&idle, &kernel, &user);
    GetProcessTimes(GetCurrentProcess(), &created, &ended, &ownKernel, &ownUser);
    return {ticks(idle), ticks(kernel) + ticks(user), ticks(ownKernel) + ticks(ownUser)}; // kernel includes idle
}

void BugRecorder::showProgress() {
    const int64_t second = (us(Clock::now()) - recording_.startedUs()) / 1'000'000;
    if (second == shownSecond_) return;
    shownSecond_ = second;
    wchar_t time[16];
    std::swprintf(time, 16, L"%d:%02d", int(second / 60), int(second % 60));
    notice_.show(L(L"GRAVANDO ", L"RECORDING ") + time + L(L"   F5: terminar e salvar", L"   F5: stop and save"), true);
}

void BugRecorder::toggle(const native::Picture& picture) {
    if (recording_.active()) return finish(picture);
    recording_.start(us(Clock::now()));
    load_ = load();
    shownSecond_ = -1;
    if (game_) SetWindowTextW(game_, L(L"Illbleed | Gravando: F5 para salvar", L"Illbleed | Recording: F5 to save").c_str());
    showProgress();
}

void BugRecorder::finish(const native::Picture& picture) {
    if (!recording_.active()) return;
    if (game_ && IsWindow(game_)) SetWindowTextW(game_, kTitle);
    try {
        const Load end = load();
        const double all = double(end.all - load_.all);
        SYSTEMTIME now{};
        GetSystemTime(&now);
        char text[200];
        std::snprintf(text, sizeof text, "%04d-%02d-%02d %02d:%02d:%02d UTC", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
                      now.wSecond);
        native::ReportLines lines;
        if (details_) lines = details_();
        lines.push_back({"salvo em", text});
        for (auto& line : systemInfo()) lines.push_back(std::move(line));
        if (all > 0) {
            std::snprintf(text, sizeof text, "%.0f%% de todo o processador, dos quais %.0f%% sao do jogo (100%% = todos os nucleos)",
                          100.0 * (all - double(end.idle - load_.idle)) / all, 100.0 * double(end.process - load_.process) / all);
            lines.push_back({"uso durante a gravacao", text});
        }
        if (disc_) lines.push_back({"leituras do disco com erro", std::to_string(disc_->failures)});
        const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::system_clock::now().time_since_epoch()).count();
        const std::string name = "bug-" + std::to_string(stamp);
        const fs::path saved = recording_.save(dir_ / "bugs", name, lines, picture);
        // A copy of the text beside illbleed.log, where RecompLauncher looks for logs
        // when the player sends a report.
        std::error_code ignored;
        fs::create_directories(dir_ / "logs", ignored);
        fs::copy_file(saved / "relatorio.txt", dir_ / "logs" / "gravacao-f5.log", fs::copy_options::overwrite_existing, ignored);
        notice_.show(L(L"Relatório salvo na pasta do jogo:\n", L"Report saved in the game folder:\n") + L"bugs\\" +
                         std::wstring(name.begin(), name.end()),
                     false, 10);
    } catch (const std::exception& problem) {
        recording_.cancel();
        const std::string why = clean(problem.what());
        error("gravacao: " + why);
        notice_.show(L(L"O relatório não foi salvo: ", L"The report was not saved: ") + std::wstring(why.begin(), why.end()), false, 10);
    }
    // Writing the files is not part of the field that comes next.
    begin_ = Clock::now();
    afterPause_ = true;
}

void BugRecorder::begin(const Counters& before) {
    begin_ = Clock::now();
    before_ = before;
    if (disc_) {
        discSectors_ = disc_->sectors;
        discUs_ = disc_->microseconds;
        if (disc_->failures != discFailures_) {
            discFailures_ = disc_->failures;
            error("leitura do disco falhou, setor " + std::to_string(disc_->lastSector));
        }
    }
}
void BugRecorder::emulating() { emulating_ = Clock::now(); }
void BugRecorder::emulated() { emulated_ = Clock::now(); }
void BugRecorder::presented() { presented_ = Clock::now(); }

void BugRecorder::slept(Clock::time_point deadline, const Counters& after, const native::Picture& picture) {
    const auto now = Clock::now();
    native::FieldSample s;
    s.startUs = us(begin_);
    s.field = after.field;
    s.renderWaitUs = int64_t((after.renderWaitSeconds - before_.renderWaitSeconds) * 1e6);
    s.soundUs = int64_t((after.soundSeconds - before_.soundSeconds) * 1e6);
    s.renderUs = int64_t((after.renderSeconds - before_.renderSeconds) * 1e6);
    s.cardUs = int64_t((after.cardSeconds - before_.cardSeconds) * 1e6);
    s.copyUs = int64_t((after.copySeconds - before_.copySeconds) * 1e6);
    if (disc_) {
        s.discUs = disc_->microseconds - discUs_;
        s.sectors = uint32_t(disc_->sectors - discSectors_);
        s.lastSector = disc_->lastSector;
    }
    s.emulationUs = std::max<int64_t>(0, us(emulated_) - us(emulating_) - s.renderWaitUs - s.soundUs - s.discUs);
    s.presentUs = us(presented_) - us(emulated_);
    s.otherUs = us(emulating_) - us(begin_);
    s.sleepUs = us(now) - us(presented_);
    s.oversleepUs = deadline > presented_ ? std::max<int64_t>(0, us(now) - us(deadline)) : 0;
    s.renders = uint32_t(after.renders - before_.renders);
    s.between = uint32_t(after.between - before_.between);
    s.audioQueueMs = float(after.audioQueueMs);
    s.underruns = uint32_t(after.underruns - before_.underruns);
    s.droppedFrames = uint32_t(after.dropped - before_.dropped);
    s.afterPause = std::exchange(afterPause_, false);
    s.pad = after.pad;
    recording_.add(s);
    meter_.add(s);
    if (recording_.active()) {
        if (recording_.full()) finish(picture);
        else showProgress();
    }
    notice_.update();
}

void BugRecorder::paused() {
    afterPause_ = true;
    if (recording_.active()) showProgress();
    notice_.update();
}

} // namespace ib::app
