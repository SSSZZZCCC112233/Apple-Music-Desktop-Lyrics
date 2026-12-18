#pragma once
#include "lyrics/Panel.h"
#include <filesystem>
#include <fstream>
#include <shlobj.h>
namespace lyrics {
inline std::filesystem::path consentPath() {
    PWSTR base = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base)))
        return {};
    std::filesystem::path dir(base);
    CoTaskMemFree(base);
    return dir / L"AppleMusicLyrics" / L"panel-consent.txt";
}
inline int readConsent() {
    std::ifstream in(consentPath(), std::ios::binary);
    char c{};
    if (!in.get(c) || in.peek() != EOF)
        return -1;
    return decodePermission(c);
}
inline bool saveConsent(bool allowed) {
    auto file = consentPath();
    if (file.empty())
        return false;
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    if (ec)
        return false;
    auto temp = file;
    temp += L".tmp";
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.put(allowed ? '1' : '0');
    out.close();
    return out &&
           MoveFileEx(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
} // namespace lyrics
