#include "Guard.h"
#include <objbase.h>
#include <oleacc.h>
#include <appmodel.h>
#include <UIAutomation.h>
#include <winrt/base.h>
#include <algorithm>
#include <utility>
using namespace winrt;
namespace lyrics {
using Element = com_ptr<IUIAutomationElement>;
using Condition = com_ptr<IUIAutomationCondition>;

static BOOL CALLBACK findWindow(HWND window, LPARAM result) {
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER))
        return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return TRUE;
    wchar_t family[128]{}, path[MAX_PATH]{};
    UINT32 size = 128;
    DWORD length = MAX_PATH;
    bool match = GetPackageFamilyName(process, &size, family) == ERROR_SUCCESS &&
                 !wcscmp(family, L"AppleInc.AppleMusicWin_nzyj5cx40ttqa") &&
                 QueryFullProcessImageNameW(process, 0, path, &length) &&
                 std::wstring_view(path).ends_with(L"\\AppleMusic.exe");
    CloseHandle(process);
    if (match) {
        *reinterpret_cast<HWND *>(result) = window;
        return FALSE;
    }
    return TRUE;
}
HWND appleWindow() {
    HWND w{};
    EnumWindows(findWindow, reinterpret_cast<LPARAM>(&w));
    return w;
}

struct Reader::Impl {
    com_ptr<IUIAutomation> automation =
        create_instance<IUIAutomation>(CLSID_CUIAutomation8, CLSCTX_INPROC_SERVER);
    HWND window{};
    Element root, toggle, view;
    com_ptr<IUIAutomationTogglePattern> button;
    com_ptr<IUIAutomationScrollPattern> scroll;
    com_ptr<IUIAutomationCacheRequest> cache;
    Condition buttons;
    TrackGuard guard;
    Frame frame{};
    PanelState state{};
    bool wasMin{}, openedMin{};
    unsigned retries{};
    uint64_t browsingUntil{}, fastUntil{}, nextAttempt{}, refresh{}, epoch{}, lastToggle{};
    double lastScroll = -9;
    Impl() {
        check_hresult(automation->CreateCacheRequest(cache.put()));
        check_hresult(cache->AddProperty(UIA_NamePropertyId));
        check_hresult(cache->AddProperty(UIA_BoundingRectanglePropertyId));
        VARIANT type{};
        type.vt = VT_I4;
        type.lVal = UIA_ButtonControlTypeId;
        check_hresult(
            automation->CreatePropertyCondition(UIA_ControlTypePropertyId, type, buttons.put()));
    }
    Element byId(const wchar_t *id) {
        Element found;
        Condition cond;
        VARIANT v{};
        v.vt = VT_BSTR;
        v.bstrVal = SysAllocString(id);
        auto hr = automation->CreatePropertyCondition(UIA_AutomationIdPropertyId, v, cond.put());
        VariantClear(&v);
        check_hresult(hr);
        check_hresult(root->FindFirst(TreeScope_Descendants, cond.get(), found.put()));
        return found;
    }
    void resetView() {
        view = nullptr;
        scroll = nullptr;
        frame = {};
        lastScroll = -9;
        refresh = 0;
    }
    void forget() {
        resetView();
        root = nullptr;
        button = nullptr;
        toggle = nullptr;
    }
    void restore() {
        if (state.owned && button && !state.manual) {
            ToggleState value{};
            if (SUCCEEDED(button->get_CurrentToggleState(&value)) && value == ToggleState_On)
                button->Toggle();
        }
        state.owned = false;
        state.open = false;
        resetView();
    }
    ~Impl() { restore(); }
    void collect() {
        RECT area{};
        check_hresult(view->get_CurrentBoundingRectangle(&area));
        com_ptr<IUIAutomationElementArray> rows;
        check_hresult(
            view->FindAllBuildCache(TreeScope_Descendants, buttons.get(), cache.get(), rows.put()));
        int count = 0;
        check_hresult(rows->get_Length(&count));
        frame.rows.clear();
        for (int i = 0; i < count; i++) {
            Element row;
            if (FAILED(rows->GetElement(i, row.put())))
                continue;
            RECT rect{};
            row->get_CachedBoundingRectangle(&rect);
            BSTR name = nullptr;
            row->get_CachedName(&name);
            Row item;
            if (name) {
                item.text.assign(name, SysStringLen(name));
                SysFreeString(name);
            }
            item.height = rect.bottom - rect.top;
            if (item.height > 0)
                item.y = rect.top - area.top;
            frame.rows.push_back(std::move(item));
        }
        frame.dpi = GetDpiForWindow(window);
        frame.mode = frame.rows.empty() ? Mode::Loading : Mode::Timed;
    }
    Frame sample(const Snapshot &s, int permission, bool hidden, bool independent) {
        const auto now = GetTickCount64();
        if (!IsWindow(window)) {
            forget();
            state = {};
            window = appleWindow();
            retries = 0;
            nextAttempt = 0;
        }
        if (!window || !s.active || hidden) {
            restore();
            return {};
        }
        const bool minimized = IsIconic(window) != 0;
        if (wasMin != minimized || epoch != s.epoch || permission != state.permission ||
            s.relocate) {
            if (wasMin != minimized) {
                if (!minimized && openedMin && permission != 1)
                    restore();
                state.manual = false;
                wasTransition = true;
                wasMin = minimized;
            }
            resetView();
            browsingUntil = 0;
            retries = 0;
            nextAttempt = 0;
            epoch = s.epoch;
        }
        state.permission = permission;
        state.minimized = minimized;
        if (independent) {
            // A verified timeline no longer needs UIA polling. Preserve the
            // user's panel and the root used for the optional seek control.
            if (state.owned && !minimized && permission != 1)
                restore();
            else if (view || !frame.rows.empty())
                resetView();
            return {};
        }
        if (now < nextAttempt)
            return frame;
        if (!root) {
            check_hresult(automation->ElementFromHandle(window, root.put()));
            toggle = byId(L"LyricsToggleButton");
            if (!toggle)
                throw hresult_error(E_FAIL);
            check_hresult(toggle->GetCurrentPatternAs(
                UIA_TogglePatternId, guid_of<IUIAutomationTogglePattern>(), button.put_void()));
        }
        ToggleState value{};
        check_hresult(button->get_CurrentToggleState(&value));
        bool open = value == ToggleState_On;
        observe(state, open, wasTransition);
        wasTransition = false;
        if (decidePanel(state) == Action::Restore) {
            restore();
            frame.mode = Mode::Info;
            return frame;
        }
        if (!open) {
            state.owned = false;
            resetView();
            auto act = decidePanel(state);
            if (act == Action::AskOnce) {
                frame.mode = Mode::Ask;
                return frame;
            }
            if (act == Action::Leave) {
                frame.mode = Mode::Info;
                return frame;
            }
            BOOL enabled{};
            check_hresult(toggle->get_CurrentIsEnabled(&enabled));
            if (!enabled) {
                frame.mode = Mode::Info;
                nextAttempt = now + 2500;
                return frame;
            }
            if (now < lastToggle + 1000 || retries >= 3) {
                frame.mode = Mode::Unavailable;
                return frame;
            }
            if (minimized && !IsIconic(window))
                return frame;
            check_hresult(button->Toggle());
            opened(state);
            openedMin = minimized;
            lastToggle = now;
            nextAttempt = now + 250;
            retries++;
            return frame;
        }
        if (!view) {
            view = byId(L"TimeBasedLyrics");
            if (!view) {
                // Plain lyrics must come from a dedicated lyrics container, never the song list.
                auto plain = byId(L"StaticLyrics");
                if (!plain)
                    plain = byId(L"NonTimeBasedLyrics");
                if (plain) {
                    BSTR name = nullptr;
                    plain->get_CurrentName(&name);
                    std::wstring body = name ? name : L"";
                    SysFreeString(name);
                    frame.rows.clear();
                    for (size_t start = 0; start < body.size();) {
                        auto end = body.find_first_of(L"\r\n", start);
                        auto text = body.substr(start, end - start);
                        if (!text.empty())
                            frame.rows.push_back({std::move(text), L""});
                        if (end == std::wstring::npos)
                            break;
                        start = end + 1;
                    }
                    if (!frame.rows.empty()) {
                        frame.mode = Mode::Text;
                        nextAttempt = now + 3000;
                        return frame;
                    }
                }
                nextAttempt = retryAt(++retries, now);
                if (retries > 3)
                    frame.mode = Mode::Unavailable;
                return frame;
            }
            view->GetCurrentPatternAs(UIA_ScrollPatternId, guid_of<IUIAutomationScrollPattern>(),
                                      scroll.put_void());
        }
        double pct = -1;
        if (scroll)
            check_hresult(scroll->get_CurrentVerticalScrollPercent(&pct));
        if (pct != lastScroll || now >= refresh) {
            if (!minimized && pct != lastScroll && lastScroll >= 0) {
                LASTINPUTINFO input{sizeof(input), 0};
                POINT pt{};
                RECT bounds{};
                if (GetLastInputInfo(&input) && GetCursorPos(&pt) &&
                    SUCCEEDED(view->get_CurrentBoundingRectangle(&bounds)) &&
                    onManualInput(GetTickCount(), input.dwTime, PtInRect(&bounds, pt) != FALSE,
                                  GetForegroundWindow() == window))
                    browsingUntil = now + 3200;
            }
            collect();
            if (frame.rows.empty()) {
                nextAttempt = retryAt(++retries, now);
                if (retries > 3) {
                    resetView();
                    frame.mode = Mode::Unavailable;
                }
                return frame;
            }
            retries = 0;
            frame.scroll = pct;
            if (pct != lastScroll)
                fastUntil = now + 550;
            refresh = now + (now < fastUntil ? 22 : 550);
            lastScroll = pct;
        }
        frame.manual = now < browsingUntil;
        return frame;
    }
    bool wasTransition{};
};
Reader::Reader() : impl(std::make_unique<Impl>()) {}
Reader::~Reader() = default;
bool Reader::scrubber(int64_t duration, int permille) {
    try {
        if (!impl->root || !IsWindow(impl->window))
            return false;
        auto control = impl->byId(L"LCDScrubber");
        if (!control)
            return false;
        com_ptr<IUIAutomationRangeValuePattern> pattern;
        check_hresult(control->GetCurrentPatternAs(UIA_RangeValuePatternId,
                                                   guid_of<IUIAutomationRangeValuePattern>(),
                                                   pattern.put_void()));
        if (!pattern)
            return false;
        double low{}, high{};
        BOOL readOnly = TRUE;
        check_hresult(pattern->get_CurrentMinimum(&low));
        check_hresult(pattern->get_CurrentMaximum(&high));
        check_hresult(pattern->get_CurrentIsReadOnly(&readOnly));
        if (!validScrubber(low, high, duration, !!readOnly))
            return false;
        if (permille < 0)
            return true;
        return permille <= 1000 &&
               SUCCEEDED(pattern->SetValue(low + (high - low) * permille / 1000.));
    } catch (...) {
        return false;
    }
}
Frame Reader::read(const Snapshot &s, int permission, bool hidden, bool independent) {
    Frame f;
    try {
        f = impl->sample(s, permission, hidden, independent);
    } catch (const winrt::hresult_error &) {
        impl->forget();
        const auto n = ++impl->retries;
        impl->nextAttempt = retryAt(n, GetTickCount64());
        impl->frame.mode = f.mode = Mode::Unavailable;
    }
    if (!f.rows.empty() && !impl->guard.acceptTrack(s, fingerprint(f), f.scroll)) {
        // Don't show (or offer manual browsing of) a previous song's cached body.
        f = {};
        if (s.position > 12000)
            f.mode = Mode::Unavailable;
    }
    f.epoch = s.epoch;
    f.title = s.title;
    f.artist = s.artist;
    return f;
}
} // namespace lyrics
