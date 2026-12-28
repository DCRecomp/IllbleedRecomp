// SPDX-License-Identifier: MIT
#include "campaign_window.hpp"

#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <ctime>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
namespace ib::app {
namespace {
constexpr const wchar_t* kMonitorLock = L"campanha.trava";

std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

fs::path programFile() {
    std::wstring name(32768, L'\0');
    name.resize(GetModuleFileNameW(nullptr, name.data(), DWORD(name.size())));
    return name;
}

unsigned replayWorkers() { return std::clamp(std::thread::hardware_concurrency() / 3, 1u, 3u); }

constexpr UINT kProgress = WM_APP + 1, kChecked = WM_APP + 2;
constexpr UINT_PTR kGameTimer = 1;
enum Id { IdPlay = 100, IdCheck, IdStop, IdWatch, IdFolder, IdNew, IdHelp, IdList };

const wchar_t* const kHelp =
    L"1. Clique em \"Jogar e gravar\". O jogo abre e grava tudo o que você faz.\n"
    L"2. Antes de parar, salve numa câmera de fotos do jogo (a resposta \"No\" já vem marcada: escolha \"Yes\"). "
    L"Depois feche a janela do jogo.\n"
    L"3. Volte quando quiser, clique em \"Jogar e gravar\" de novo e escolha LOAD GAME: a sessão continua do último save.\n\n"
    L"Se o jogo ou o computador cair, nada se perde além do que veio depois do último save.\n"
    L"Quando o jogo fecha, esta janela joga a sessão de novo sozinha, sem imagem, e confere se ficou igual. "
    L"Você pode voltar a jogar antes de ela acabar.\n"
    L"F5 durante o jogo marca um problema na gravação.\n"
    L"No fim do jogo, deixe os créditos passarem inteiros: é por eles que a campanha sabe que você terminou.\n"
    L"\"Assistir\" mostra de novo a sessão marcada na lista, com imagem e som, sem gravar nada.\n\n"
    L"Seus saves de fora da campanha não são usados nem alterados. Não mude nada na pasta da campanha.\n"
    L"O guia completo está em GUIA-DA-PARTIDA.txt, na pasta do jogo.";

class Monitor {
public:
    Monitor(HINSTANCE instance, const MonitorOptions& options) : instance_(instance), options_(options) {
        if (options_.root.empty()) {
            wchar_t base[MAX_PATH * 2];
            if (!GetEnvironmentVariableW(L"LOCALAPPDATA", base, DWORD(std::size(base)))) throw std::runtime_error("LOCALAPPDATA não existe");
            options_.root = fs::path(base) / L"IllbleedRecomp" / L"campanhas";
        }
        program_ = fileSha256(programFile());
    }
    ~Monitor() { stopCheck(); if (game_) CloseHandle(game_); if (font_) DeleteObject(font_); }

    int run() {
        if (!openLatest()) create();
        SetProcessDPIAware(); // sharp text on a scaled screen; the game is another process
        if (const HDC screen = GetDC(nullptr)) { dpi_ = GetDeviceCaps(screen, LOGPIXELSX); ReleaseDC(nullptr, screen); }
        modernControls();
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_PROGRESS_CLASS | ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&controls);
        NONCLIENTMETRICSW metrics{};
        metrics.cbSize = sizeof(metrics);
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
        font_ = CreateFontIndirectW(&metrics.lfMessageFont);
        WNDCLASSW cls{};
        cls.lpfnWndProc = proc;
        cls.hInstance = instance_;
        cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
        cls.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(1)); // app/res/program.rc.in
        cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        cls.lpszClassName = L"IllbleedCampanha";
        RegisterClassW(&cls);
        window_ = CreateWindowExW(0, cls.lpszClassName, options_.test ? L"Illbleed: campanha gravada (teste)" : L"Illbleed: campanha gravada",
                                  WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, px(860), px(520), nullptr, nullptr, instance_, this);
        if (!window_) throw std::runtime_error("a janela não abriu");
        summary_ = control(L"STATIC", SS_NOPREFIX);
        list_ = control(WC_LISTVIEWW, WS_BORDER | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_NOSORTHEADER, IdList);
        ListView_SetExtendedListViewStyle(list_, LVS_EX_FULLROWSELECT);
        const std::pair<const wchar_t*, int> columns[] = {{L"Sessão", 60}, {L"Início", 140}, {L"Tempo", 90}, {L"Saves", 55},
                                                          {L"Como terminou", 150}, {L"Conferência", 300}};
        for (int i = 0; i < int(std::size(columns)); ++i) {
            LVCOLUMNW c{};
            c.mask = LVCF_TEXT | LVCF_WIDTH;
            c.pszText = const_cast<wchar_t*>(columns[i].first);
            c.cx = px(columns[i].second);
            SendMessageW(list_, LVM_INSERTCOLUMNW, WPARAM(i), LPARAM(&c));
        }
        play_ = button(L"Jogar e gravar", IdPlay, BS_DEFPUSHBUTTON);
        check_ = button(L"Conferir tudo", IdCheck);
        stop_ = button(L"Parar", IdStop);
        watch_ = button(L"Assistir", IdWatch);
        folder_ = button(L"Abrir a pasta", IdFolder);
        new_ = button(L"Nova campanha", IdNew);
        help_ = button(L"Ajuda", IdHelp);
        status_ = control(L"STATIC", SS_NOPREFIX);
        progress_ = control(PROGRESS_CLASSW, 0);
        SendMessageW(progress_, PBM_SETRANGE32, 0, 1000);
        layout();
        SetTimer(window_, kGameTimer, 500, nullptr);
        settle();
        ShowWindow(window_, SW_SHOWNORMAL);
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_F1) { SendMessageW(window_, WM_COMMAND, IdHelp, 0); continue; }
            if (IsDialogMessageW(window_, &msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return 0;
    }

private:
    enum class Mode { Idle, Playing, Checking };

    int px(int points) const { return MulDiv(points, dpi_, 96); }
    // The current look of Windows for the buttons and the list: the version 6 controls, asked for through the manifest that
    // shell32.dll carries, as the program has none. Without it the window works the same, with the old look.
    static void modernControls() {
        wchar_t folder[MAX_PATH];
        if (!GetSystemDirectoryW(folder, UINT(std::size(folder)))) return;
        ACTCTXW request{};
        request.cbSize = sizeof(request);
        request.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_ASSEMBLY_DIRECTORY_VALID;
        request.lpSource = L"shell32.dll";
        request.lpAssemblyDirectory = folder;
        request.lpResourceName = MAKEINTRESOURCEW(124);
        ULONG_PTR cookie = 0;
        if (const HANDLE context = CreateActCtxW(&request); context != INVALID_HANDLE_VALUE) ActivateActCtx(context, &cookie);
    }

    HWND control(const wchar_t* cls, DWORD style, int id = 0, const wchar_t* text = L"") {
        HWND h = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, window_,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance_, nullptr);
        SendMessageW(h, WM_SETFONT, WPARAM(font_), TRUE);
        return h;
    }
    HWND button(const wchar_t* text, int id, DWORD style = BS_PUSHBUTTON) { return control(L"BUTTON", style | WS_TABSTOP, id, text); }
    void say(const std::wstring& text) { SetWindowTextW(status_, text.c_str()); }
    int ask(const std::wstring& text, UINT kind) { return MessageBoxW(window_, text.c_str(), L"Illbleed", kind); }

    // ---- Campaigns ----
    bool use(const fs::path& folder) {
        auto lock = std::make_unique<FileLock>(folder / kMonitorLock);
        if (!lock->held()) throw std::runtime_error("Esta campanha já está aberta em outra janela.");
        campaign_.emplace(Campaign::open(folder));
        lock_ = std::move(lock);
        facts_.clear();
        return true;
    }
    bool openLatest() {
        std::vector<fs::path> found;
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(options_.root, ec))
            if (fs::exists(entry.path() / Campaign::kFile)) found.push_back(entry.path());
        std::sort(found.rbegin(), found.rend()); // the name is the date
        for (const auto& folder : found) {
            const bool test = folder.filename().wstring().rfind(L"teste-", 0) == 0;
            if (test == options_.test) return use(folder);
        }
        return false;
    }
    void create() {
        const std::time_t now = std::time(nullptr);
        std::tm t{};
        localtime_s(&t, &now);
        char name[64];
        std::strftime(name, sizeof name, options_.test ? "teste-%Y%m%d-%H%M%S" : "campanha-%Y%m%d-%H%M%S", &t);
        Campaign::create(options_.root / name, options_.test);
        use(options_.root / name);
    }

    // ---- Playing ----
    fs::path gameLock() const { return campaign_->sessionFolder(campaign_->pending()->number) / kGameLock; }
    void play() {
        const auto next = campaign_->begin(options_.version, program_);
        if (!next.notice.empty()) ask(widen(next.notice), MB_OK | MB_ICONINFORMATION);
        try { game_ = startGame(L"--gravar", next.folder, options_.route); }
        catch (const std::exception&) { campaign_->finish(); throw; }
        refresh();
    }
    static HANDLE startGame(const std::wstring& option, const fs::path& folder, const fs::path& route = {}) {
        const auto file = programFile();
        std::wstring line = L"\"" + file.wstring() + L"\" " + option + L" \"" + folder.wstring() + L"\"";
        if (!route.empty()) line += L" --rota \"" + route.wstring() + L"\"";
        STARTUPINFOW start{};
        start.cb = sizeof(start);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(file.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, file.parent_path().c_str(), &start, &process))
            throw std::runtime_error("o jogo não abriu (erro " + std::to_string(GetLastError()) + " do Windows)");
        CloseHandle(process.hThread);
        return process.hProcess;
    }
    // The session marked in the list, or the last one that can be seen.
    const CampaignSession* watched() const {
        const auto& all = campaign_->sessions();
        const int marked = ListView_GetNextItem(list_, -1, LVNI_SELECTED);
        if (marked >= 0 && size_t(marked) < all.size()) return all[size_t(marked)].state == CampaignSession::State::Closed ? &all[size_t(marked)] : nullptr;
        for (size_t i = all.size(); i--;) if (all[i].state == CampaignSession::State::Closed) return &all[i];
        return nullptr;
    }
    void watch() {
        const auto* s = watched();
        if (!s) { say(L"Marque na lista uma sessão gravada para assistir."); return; }
        CloseHandle(startGame(L"--assistir", campaign_->sessionFolder(s->number))); // it only reads: nothing to wait for
        say(L"Assistindo à sessão " + std::to_wstring(s->number) + L" em outra janela.");
    }
    bool gameOpen() const {
        if (!campaign_->pending()) return false;
        return (game_ && WaitForSingleObject(game_, 0) == WAIT_TIMEOUT) || FileLock::taken(gameLock());
    }
    // The pending session, if the game is not open any more; also one left by a power failure.
    void settle() {
        if (gameOpen()) { refresh(); return; }
        if (game_) { CloseHandle(game_); game_ = nullptr; }
        bool played = false;
        if (campaign_->pending()) {
            campaign_->finish();
            played = campaign_->sessions().back().state == CampaignSession::State::Closed;
            if (!played)
                say(campaign_->sessions().back().state == CampaignSession::State::Lost
                        ? L"A gravação da última sessão não pôde ser lida. Ela fica fora da campanha."
                        : L"Nada foi gravado na última sessão.");
        }
        refresh();
        if (played) check(true);
        else warnAltered();
    }
    void warnAltered() {
        for (const auto& s : campaign_->sessions()) {
            if (s.state != CampaignSession::State::Closed) continue;
            if (const auto texts = campaign_->altered(s); !texts.empty()) { say(L"Atenção: " + widen(texts.front())); return; }
        }
    }

    // ---- Checking ----
    void check(bool onlyNew) {
        stopCheck();
        stopping_ = false;
        checking_ = true;
        SendMessageW(progress_, PBM_SETPOS, 0, 0);
        refresh();
        say(L"Conferindo: o jogo é repetido sem imagem, mais rápido que ao vivo.");
        worker_ = std::thread([this, onlyNew, round = ++round_] {
            std::string error;
            Campaign::Verdict verdict;
            try {
                Campaign::Check c;
                c.program = program_;
                c.workers = replayWorkers();
                c.onlyNew = onlyNew;
                c.cancel = &stopping_;
                c.progress = [this](uint64_t done, uint64_t of) { PostMessageW(window_, kProgress, WPARAM(of ? done * 1000 / of : 0), 0); };
                verdict = campaign_->verify(options_.replay, c);
                if (!verdict.cancelled) campaign_->writeReport(verdict);
            } catch (const std::exception& e) { error = e.what(); }
            {
                std::lock_guard lock(mutex_);
                verdict_ = std::move(verdict);
                error_ = std::move(error);
            }
            PostMessageW(window_, kChecked, WPARAM(round), 0);
        });
    }
    void stopCheck() {
        stopping_ = true;
        if (worker_.joinable()) worker_.join();
        checking_ = false;
    }
    void checked(unsigned round) {
        if (!checking_ || round != round_) return; // stopped meanwhile
        if (worker_.joinable()) worker_.join();
        checking_ = false;
        SendMessageW(progress_, PBM_SETPOS, verdict_.cancelled ? 0 : 1000, 0);
        refresh();
        if (!error_.empty()) say(L"Não foi possível conferir: " + widen(error_));
        else if (verdict_.cancelled) say(L"Conferência parada.");
        else if (!verdict_.ok()) say(L"Resultado: REPROVADA. " + widen(verdict_.problems.empty() ? "" : verdict_.problems.front()));
        else say(L"Resultado: " + widen(verdict_.headline(campaign_->test())));
    }

    // ---- Picture ----
    // Not while a check runs: it writes in the same campaign.
    void refresh() {
        const bool playing = gameOpen();
        EnableWindow(play_, !playing);
        EnableWindow(check_, !playing && !checking_ && std::any_of(campaign_->sessions().begin(), campaign_->sessions().end(), [](const auto& s) {
            return s.state == CampaignSession::State::Closed;
        }));
        EnableWindow(stop_, checking_);
        EnableWindow(watch_, std::any_of(campaign_->sessions().begin(), campaign_->sessions().end(), [](const auto& s) {
            return s.state == CampaignSession::State::Closed;
        }));
        EnableWindow(new_, !playing && !checking_);
        if (playing) say(L"O jogo está aberto. Salve em um ponto de save antes de fechar a janela dele.");
        const auto& sessions = campaign_->sessions();
        uint64_t total = 0;
        unsigned counted = 0;
        const SessionFacts* last = nullptr;
        SendMessageW(list_, WM_SETREDRAW, FALSE, 0);
        ListView_DeleteAllItems(list_);
        facts_.resize(sessions.size());
        for (size_t i = 0; i < sessions.size(); ++i) {
            using State = CampaignSession::State;
            const auto& s = sessions[i];
            std::wstring time, saves, end, state;
            if (s.state == State::Closed) {
                if (!facts_[i]) facts_[i] = campaign_->facts(s);
                const auto& f = *facts_[i];
                time = widen(playedTime(f.fields));
                saves = std::to_wstring(f.saves);
                end = f.readable ? widen(f.end) : L"não pode ser lida";
                state = s.checked.empty() ? L"ainda não conferida" : L"igual";
                std::string problem;
                for (const auto& l : verdict_.sessions) if (l.number == s.number && !l.ok) problem = l.text;
                if (!problem.empty()) state = widen(problem);
                total += f.fields;
                ++counted;
                last = &f;
            } else {
                end = s.state == State::Open ? L"jogando" : s.state == State::Empty ? L"nada foi gravado" : L"gravação perdida";
                state = s.state == State::Open ? L"" : L"fora da campanha";
            }
            std::string opened = s.opened;
            std::replace(opened.begin(), opened.end(), 'T', ' ');
            const std::wstring cells[] = {std::to_wstring(s.number), widen(opened), time, saves, end, state};
            LVITEMW item{};
            item.mask = LVIF_TEXT;
            item.iItem = int(i);
            for (int c = 0; c < int(std::size(cells)); ++c) {
                item.iSubItem = c;
                item.pszText = const_cast<wchar_t*>(cells[c].c_str());
                SendMessageW(list_, c ? LVM_SETITEMW : LVM_INSERTITEMW, 0, LPARAM(&item));
            }
        }
        if (!sessions.empty()) ListView_EnsureVisible(list_, int(sessions.size()) - 1, FALSE);
        SendMessageW(list_, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list_, nullptr, TRUE);

        std::wstring text = L"Tempo gravado: " + widen(playedTime(total)) + L" em " + std::to_wstring(counted) + (counted == 1 ? L" sessão.\n" : L" sessões.\n");
        if (!counted) text += L"Clique em \"Jogar e gravar\" para começar do início do jogo.";
        else if (!last->saves) text += L"Atenção: a última sessão não teve save. A próxima começa do mesmo ponto em que ela começou.";
        else {
            const uint64_t after = last->fields - std::min(last->fields, last->lastSave);
            text += L"Último save: " + widen(playedTime(after)) + L" antes do fim da última sessão. A próxima continua dele.";
        }
        SetWindowTextW(summary_, text.c_str());
    }
    void layout() {
        RECT r;
        GetClientRect(window_, &r);
        const int m = px(12), gap = px(8), w = r.right, h = r.bottom;
        MoveWindow(summary_, m, m, w - 2 * m, px(38), TRUE);
        const int top = m + px(44), bottom = h - m - px(18 + 36 + 30) - 2 * gap;
        MoveWindow(list_, m, top, w - 2 * m, std::max(px(60), bottom - gap - top), TRUE);
        int x = m;
        for (HWND b : {play_, check_, stop_, watch_, folder_, new_, help_}) { MoveWindow(b, x, bottom, px(108), px(30), TRUE); x += px(108) + gap; }
        MoveWindow(status_, m, bottom + px(30) + gap, w - 2 * m, px(36), TRUE);
        MoveWindow(progress_, m, h - m - px(18), w - 2 * m, px(18), TRUE);
    }

    void command(int id) {
        switch (id) {
        case IdPlay:
            stopCheck();
            if (!gameOpen()) play();
            break;
        case IdCheck: check(false); break;
        case IdStop: stopping_ = true; break;
        case IdWatch: watch(); break;
        case IdFolder: ShellExecuteW(window_, L"open", campaign_->folder().c_str(), nullptr, nullptr, SW_SHOW); break;
        case IdNew:
            if (ask(L"Começar outra campanha, do início do jogo? A atual continua guardada na pasta, mas esta janela passa a usar a nova.",
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) break;
            create();
            verdict_ = {};
            refresh();
            say(L"");
            break;
        case IdHelp: ask(kHelp, MB_OK | MB_ICONINFORMATION); break;
        case IDCANCEL: SendMessageW(window_, WM_CLOSE, 0, 0); break;
        default: break;
        }
    }
    LRESULT message(UINT msg, WPARAM wParam, LPARAM lParam) {
        try {
            switch (msg) {
            case WM_COMMAND: command(LOWORD(wParam)); return 0;
            case WM_TIMER: if (!checking_ && campaign_ && campaign_->pending() && !gameOpen()) settle(); return 0;
            case kProgress: if (checking_) SendMessageW(progress_, PBM_SETPOS, wParam, 0); return 0;
            case kChecked: checked(unsigned(wParam)); return 0;
            case WM_SIZE: if (progress_) layout(); return 0;
            case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(lParam)->ptMinTrackSize = {px(840), px(380)}; return 0;
            case WM_DESTROY: stopCheck(); PostQuitMessage(0); return 0;
            default: break;
            }
        } catch (const std::exception& error) {
            say(L"Problema: " + widen(error.what()));
            ask(widen(error.what()), MB_OK | MB_ICONERROR);
            return 0;
        }
        return DefWindowProcW(window_, msg, wParam, lParam);
    }
    static LRESULT CALLBACK proc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == WM_NCCREATE) {
            auto* self = static_cast<Monitor*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
            self->window_ = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<Monitor*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        return self ? self->message(msg, wParam, lParam) : DefWindowProcW(window, msg, wParam, lParam);
    }

    HINSTANCE instance_;
    MonitorOptions options_;
    std::string program_;
    std::unique_ptr<FileLock> lock_;
    std::optional<Campaign> campaign_;
    std::vector<std::optional<SessionFacts>> facts_;
    HANDLE game_ = nullptr;
    std::thread worker_;
    std::atomic<bool> stopping_{false};
    bool checking_ = false; // the window's thread only, as round_: which check this is
    unsigned round_ = 0;
    std::mutex mutex_;
    Campaign::Verdict verdict_;
    std::string error_;
    int dpi_ = 96;
    HFONT font_ = nullptr;
    HWND window_ = nullptr, summary_ = nullptr, list_ = nullptr, play_ = nullptr, check_ = nullptr, stop_ = nullptr, watch_ = nullptr, folder_ = nullptr,
         new_ = nullptr, help_ = nullptr, status_ = nullptr, progress_ = nullptr;
};
} // namespace

FileLock::FileLock(const fs::path& file)
    : file_(CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE, nullptr)) {}
FileLock::~FileLock() { if (held()) CloseHandle(file_); }
bool FileLock::taken(const fs::path& file) {
    const HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); return false; }
    const DWORD error = GetLastError();
    return error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED;
}

int campaignWindow(HINSTANCE instance, const MonitorOptions& options) {
    // A second start brings the open window to the front.
    if (const HWND open = FindWindowW(L"IllbleedCampanha", options.test ? L"Illbleed: campanha gravada (teste)" : L"Illbleed: campanha gravada")) {
        if (IsIconic(open)) ShowWindow(open, SW_RESTORE);
        SetForegroundWindow(open);
        return 0;
    }
    return Monitor(instance, options).run();
}

int checkCampaign(const fs::path& folder, const Campaign::Replay& replay) {
    try {
        if (!fs::exists(folder / Campaign::kFile)) throw std::runtime_error("não há uma campanha nesta pasta");
        const FileLock lock(folder / kMonitorLock);
        if (!lock.held()) throw std::runtime_error("a campanha está aberta em outra janela");
        auto campaign = Campaign::open(folder);
        if (const auto* s = campaign.pending()) {
            if (FileLock::taken(campaign.sessionFolder(s->number) / kGameLock)) throw std::runtime_error("o jogo ainda está aberto");
            campaign.finish();
        }
        Campaign::Check c;
        c.program = fileSha256(programFile());
        c.workers = replayWorkers();
        std::mutex mutex;
        uint64_t shown = 0;
        c.progress = [&](uint64_t done, uint64_t of) {
            std::lock_guard guard(mutex);
            if (!of || done * 20 / of <= shown) return;
            shown = done * 20 / of;
            std::printf("%llu%%\n", static_cast<unsigned long long>(shown * 5));
            std::fflush(stdout);
        };
        const auto verdict = campaign.verify(replay, c);
        campaign.writeReport(verdict);
        std::fputs(campaign.report(verdict).c_str(), stdout);
        return verdict.ok() ? 0 : 1;
    } catch (const std::exception& error) {
        std::printf("não conferida: %s\n", error.what());
        return 2;
    }
}

} // namespace ib::app
