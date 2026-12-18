#include "Lifecycle.h"
#include <appmodel.h>
#include <cwchar>
// Separate Win32 process. No UI Automation or rendering libraries when idle.
namespace {
lyrics::Lifecycle state;
HWND host{};
bool scheduled = false;
bool observe = false;
DWORD applePid(HWND w) {
    if (!IsWindowVisible(w) || GetWindow(w, GW_OWNER) || GetAncestor(w, GA_ROOT) != w)
        return 0;
    DWORD pid{};
    GetWindowThreadProcessId(w, &pid);
    if (!pid || pid == GetCurrentProcessId())
        return 0;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return 0;
    wchar_t family[128]{}, path[MAX_PATH]{};
    UINT32 count = 128;
    DWORD n = MAX_PATH;
    bool ok = GetPackageFamilyName(process, &count, family) == ERROR_SUCCESS &&
              !wcscmp(family, L"AppleInc.AppleMusicWin_nzyj5cx40ttqa") &&
              QueryFullProcessImageName(process, 0, path, &n) && wcsrchr(path, L'\\') &&
              !_wcsicmp(wcsrchr(path, L'\\'), L"\\AppleMusic.exe");
    CloseHandle(process);
    return ok ? pid : 0;
}
BOOL CALLBACK findPlayer(HWND w, LPARAM data) {
    DWORD pid = applePid(w);
    if (!pid)
        return TRUE;
    *reinterpret_cast<DWORD *>(data) = pid;
    return FALSE;
}
bool launch() {
    wchar_t path[MAX_PATH]{};
    auto n = GetModuleFileName(nullptr, path, MAX_PATH);
    if (!n || n >= MAX_PATH)
        return false;
    auto slash = wcsrchr(path, L'\\');
    if (!slash)
        return false;
    if (MAX_PATH - (slash + 1 - path) < 24)
        return false;
    wcscpy_s(slash + 1, MAX_PATH - (slash + 1 - path), L"AppleMusicLyrics.exe");
    STARTUPINFO si{sizeof(si)};
    PROCESS_INFORMATION proc{};
    if (!CreateProcessW(path, nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &proc))
        return false;
    CloseHandle(proc.hThread);
    CloseHandle(proc.hProcess);
    return true;
}
void scan() {
    DWORD pid{};
    EnumWindows(findPlayer, reinterpret_cast<LPARAM>(&pid));
    // A transient hide or minimize is not a new instance.
    if (!pid && state.attached) {
        HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, state.attached);
        if (process) {
            bool alive = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
            CloseHandle(process);
            if (alive)
                return;
        }
    }
    if (state.shouldLaunch(pid) && (observe || launch()))
        state.started(pid);
}
void CALLBACK event(HWINEVENTHOOK, DWORD, HWND w, LONG obj, LONG child, DWORD, DWORD) {
    if (w && obj == OBJID_WINDOW && !child && !scheduled && applePid(w)) {
        scheduled = true;
        SetTimer(host, 2, 180, nullptr);
    }
}
LRESULT CALLBACK messages(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TIMER) {
        if (w == 2) {
            KillTimer(h, 2);
            scheduled = false;
        }
        scan();
        return 0;
    }
    if (m == WM_CLOSE) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(h, m, w, l);
}
} // namespace
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR args, int) {
    observe = !wcscmp(args, L"--dry-run");
    HANDLE mutex = CreateMutex(nullptr, FALSE,
                               observe ? L"Local\\AMLyrics.TestWatch" : L"Local\\AMLyrics.Watch");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS)
        return 0;
    WNDCLASS wc{};
    wc.hInstance = inst;
    wc.lpfnWndProc = messages;
    wc.lpszClassName = observe ? L"AMLyrics.TestWatch" : L"AMLyrics.Watch";
    RegisterClass(&wc);
    host = CreateWindowEx(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr,
                          nullptr, inst, nullptr);
    if (!host)
        return 1;
    auto hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, event, 0, 0,
                                WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    SetTimer(host, 1, hook ? 15000 : 2500, nullptr);
    scan();
    MSG msg{};
    while (GetMessage(&msg, nullptr, 0, 0) > 0)
        DispatchMessage(&msg);
    if (hook)
        UnhookWinEvent(hook);
    DestroyWindow(host);
    CloseHandle(mutex);
    return 0;
}
