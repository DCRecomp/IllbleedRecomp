// SPDX-License-Identifier: MIT
// What each program tells Windows about itself: product, description, version, author, icon and manifest; and that
// no folder of the PC that built it stays inside. Arguments: VERSION SOURCE_FOLDER PROGRAM.exe...
#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace {
int failures = 0;
void check(bool ok, const std::wstring& what) {
    if (ok) return;
    std::wcerr << L"FAIL: " << what << L'\n';
    ++failures;
}

std::wstring text(const std::vector<char>& info, const wchar_t* name) {
    void* value = nullptr;
    UINT size = 0;
    const std::wstring key = std::wstring(L"\\StringFileInfo\\040904B0\\") + name;
    if (!VerQueryValueW(info.data(), key.c_str(), &value, &size) || !size) return {};
    return static_cast<const wchar_t*>(value);
}

void checkProgram(const fs::path& program, const std::wstring& version, std::wstring source) {
    const std::wstring name = program.filename().wstring();
    std::vector<char> info(GetFileVersionInfoSizeW(program.c_str(), nullptr));
    check(!info.empty() && GetFileVersionInfoW(program.c_str(), 0, DWORD(info.size()), info.data()), name + L": version resource");
    if (info.empty()) return;
    check(text(info, L"ProductName") == L"Illbleed Recompiled", name + L": product");
    check(text(info, L"CompanyName") == L"DCRecomp", name + L": author");
    check(!text(info, L"FileDescription").empty(), name + L": description");
    check(text(info, L"FileVersion") == version && text(info, L"ProductVersion") == version, name + L": version " + text(info, L"FileVersion"));
    check(text(info, L"OriginalFilename") == name, name + L": file name");
    VS_FIXEDFILEINFO* fixed = nullptr;
    UINT size = 0;
    if (VerQueryValueW(info.data(), L"\\", reinterpret_cast<void**>(&fixed), &size) && size) {
        const std::wstring numbers = std::to_wstring(HIWORD(fixed->dwFileVersionMS)) + L"." + std::to_wstring(LOWORD(fixed->dwFileVersionMS)) + L"." +
                                     std::to_wstring(HIWORD(fixed->dwFileVersionLS));
        check(numbers == version, name + L": version in numbers " + numbers);
    } else check(false, name + L": version in numbers");

    const HMODULE module = LoadLibraryExW(program.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    check(module != nullptr, name + L": opens");
    if (!module) return;
    const auto icon = LoadImageW(module, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, 0);
    check(icon != nullptr, name + L": icon");
    if (icon) DestroyIcon(HICON(icon));
    std::string manifest;
    if (const HRSRC found = FindResourceW(module, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(24)))
        manifest.assign(static_cast<const char*>(LockResource(LoadResource(module, found))), SizeofResource(module, found));
    check(manifest.find("level=\"asInvoker\"") != std::string::npos, name + L": runs without administrator rights");
    check(manifest.find("{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}") != std::string::npos, name + L": Windows 10 and 11");
    FreeLibrary(module);

    // The player's PC builds the game itself, and SDL's assertions keep their file names there. The other programs are
    // handed out ready to use.
    if (name == L"Illbleed.exe") return;
    std::ifstream file(program, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    for (const wchar_t slash : {L'/', L'\\'}) {
        for (auto& c : source) if (c == L'/' || c == L'\\') c = slash;
        const std::string narrow(reinterpret_cast<const char*>(fs::path(source).u8string().c_str()));
        const std::string wide(reinterpret_cast<const char*>(source.data()), source.size() * sizeof(wchar_t));
        check(bytes.find(narrow) == std::string::npos && bytes.find(wide) == std::string::npos, name + L": holds the folder it was built from");
    }
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 4) return 2;
    for (int i = 3; i < argc; ++i) checkProgram(argv[i], argv[1], argv[2]);
    if (!failures) std::cout << "program identity ok\n";
    return failures ? 1 : 0;
}
