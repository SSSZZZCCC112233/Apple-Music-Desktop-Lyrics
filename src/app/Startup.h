#pragma once
#include <windows.h>
#include <string>
#include <filesystem>
namespace lyrics {
// Mirrors the per-user Run value created by the installer. Only the explicit
// sign-in switch writes it. A copied portable build must not remove another copy.
struct Startup {
    static constexpr auto key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    static constexpr auto name = L"AppleMusicLyrics.Watcher";
    static std::wstring command() {
        wchar_t exe[32768]{};
        DWORD n = GetModuleFileName(nullptr, exe, DWORD(std::size(exe)));
        if (!n || n >= std::size(exe))
            return {};
        auto file = std::filesystem::path(exe).parent_path() / L"LyricsWatcher.exe";
        std::error_code ec;
        if (!std::filesystem::is_regular_file(file, ec))
            return {};
        return L"\"" + file.wstring() + L"\"";
    }
    static LSTATUS read(std::wstring &s) {
        wchar_t buf[2048]{};
        DWORD size = sizeof buf;
        auto code = RegGetValue(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, nullptr, buf, &size);
        if (code == ERROR_SUCCESS)
            s = buf;
        return code;
    }
    static bool enabled() {
        std::wstring entry;
        return read(entry) == ERROR_SUCCESS && !entry.empty() &&
               !_wcsicmp(command().c_str(), entry.c_str());
    }
    static bool set(bool enable) {
        auto target = command();
        if (target.empty())
            return false;
        std::wstring actual;
        const auto result = read(actual);
        if (result == ERROR_SUCCESS && _wcsicmp(actual.c_str(), target.c_str()))
            return false;
        if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND)
            return false;
        if (!enable)
            return result == ERROR_FILE_NOT_FOUND ||
                   RegDeleteKeyValue(HKEY_CURRENT_USER, key, name) == ERROR_SUCCESS;
        return RegSetKeyValue(HKEY_CURRENT_USER, key, name, REG_SZ, target.c_str(),
                              DWORD((target.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    }
};
} // namespace lyrics
