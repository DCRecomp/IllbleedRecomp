// SPDX-License-Identifier: MIT
#pragma once
// The campaign monitor (IB16.1): the window of Illbleed.exe --campanha, which
// starts the recorded sessions one after the other and checks them, and the
// same check without a window (--verificar-campanha).
#include "campaign.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <filesystem>
#include <string>

namespace ib::app {

// A file nobody else can open while this object lives. It goes away with the
// process, also when the process is killed.
class FileLock {
public:
    explicit FileLock(const std::filesystem::path& file);
    ~FileLock();
    FileLock(const FileLock&) = delete;
    FileLock& operator=(const FileLock&) = delete;
    bool held() const { return file_ != INVALID_HANDLE_VALUE; }
    static bool taken(const std::filesystem::path& file);

private:
    HANDLE file_;
};
// The game holds it in the session's folder while it records.
inline constexpr const wchar_t* kGameLock = L"jogo-aberto.trava";

struct MonitorOptions {
    std::string version;
    std::filesystem::path root; // of the campaigns; empty: %LOCALAPPDATA%\IllbleedRecomp\campanhas
    bool test = false;          // test campaigns, kept apart and never approved
    std::filesystem::path route; // test campaigns: plays the sessions instead of a person
    Campaign::Replay replay;
};
int campaignWindow(HINSTANCE instance, const MonitorOptions& options);

// 0: every session is the same game; 1: a problem in the campaign; 2: it could not be checked.
int checkCampaign(const std::filesystem::path& folder, const Campaign::Replay& replay);

} // namespace ib::app
