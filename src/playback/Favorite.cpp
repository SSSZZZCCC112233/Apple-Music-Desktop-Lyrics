#include "Favorite.h"
#include "lyrics/Reader.h"
#include <objbase.h>
#include <oleacc.h>
#include <UIAutomation.h>
#include <winrt/base.h>

namespace lyrics {
namespace {
using namespace winrt;
using Node = com_ptr<IUIAutomationElement>;
using Nodes = com_ptr<IUIAutomationElementArray>;

std::wstring name(const Node &element) {
    BSTR text{};
    check_hresult(element->get_CurrentName(&text));
    std::wstring result(text ? text : L"");
    SysFreeString(text);
    return result;
}

int count(const Nodes &nodes) {
    int size{};
    if (nodes)
        check_hresult(nodes->get_Length(&size));
    return size;
}

Node at(const Nodes &nodes, int index) {
    Node element;
    check_hresult(nodes->GetElement(index, element.put()));
    if (!element)
        throw hresult_error(E_FAIL);
    return element;
}

struct Transport {
    com_ptr<IUIAutomation> ui =
        create_instance<IUIAutomation>(CLSID_CUIAutomation8, CLSCTX_INPROC_SERVER);
    Node root, lcd;

    Nodes find(const Node &parent, const wchar_t *id, PROPERTYID key = UIA_AutomationIdPropertyId) const {
        VARIANT v{};
        v.vt = VT_BSTR;
        v.bstrVal = SysAllocString(id);
        if (!v.bstrVal)
            throw hresult_error(E_OUTOFMEMORY);
        com_ptr<IUIAutomationCondition> condition;
        auto hr = ui->CreatePropertyCondition(key, v, condition.put());
        VariantClear(&v);
        check_hresult(hr);
        Nodes nodes;
        check_hresult(parent->FindAll(TreeScope_Descendants, condition.get(), nodes.put()));
        return nodes;
    }
    Node one(const Node &parent, const wchar_t *id) const {
        auto nodes = find(parent, id);
        if (count(nodes) != 1)
            throw hresult_error(E_FAIL);
        return at(nodes, 0);
    }
    explicit Transport(HWND w) {
        check_hresult(ui->ElementFromHandle(w, root.put()));
        if (!root)
            throw hresult_error(E_FAIL);
        lcd = one(one(root, L"TransportBar"), L"LCD");
    }
    bool matches(const Snapshot &s) const {
        auto labels = find(lcd, L"ScrollingText");
        return count(labels) == 2 && matchesPlayer(s, name(at(labels, 0)), name(at(labels, 1)));
    }
};

template <class T> com_ptr<T> pattern(const Node &node, PATTERNID id) {
    com_ptr<T> result;
    check_hresult(node->GetCurrentPatternAs(id, guid_of<T>(), result.put_void()));
    if (!result)
        throw hresult_error(E_FAIL);
    return result;
}

struct PlayerWindow {
    HWND hwnd;
    bool restored{};
    bool show() {
        if (!IsIconic(hwnd))
            return true;
        restored = true;
        ShowWindowAsync(hwnd, SW_SHOWNOACTIVATE);
        for (int i = 0; i < 16 && IsIconic(hwnd); ++i)
            Sleep(35);
        if (IsIconic(hwnd))
            return false;
        Sleep(140);
        return true;
    }
    ~PlayerWindow() {
        if (restored && IsWindow(hwnd) && !IsIconic(hwnd))
            ShowWindowAsync(hwnd, SW_SHOWMINNOACTIVE);
    }
};

struct SongMenu {
    const Transport &transport;
    com_ptr<IUIAutomationWindowPattern> popup;
    com_ptr<IUIAutomationTogglePattern> toggle;
    Node item;
    explicit SongMenu(const Transport &t) : transport(t) {}
    ~SongMenu() {
        if (popup)
            popup->Close();
    }
    Favorite state() const {
        if (!item || !toggle)
            return Favorite::Unknown;
        BOOL enabled{};
        ToggleState value{};
        check_hresult(item->get_CurrentIsEnabled(&enabled));
        check_hresult(toggle->get_CurrentToggleState(&value));
        return enabled ? favoriteState(name(item), int(value)) : Favorite::Unknown;
    }
    Favorite open() {
        const auto &t = transport;
        // Never consume or dismiss a flyout that was already on screen.
        if (count(t.find(t.root, L"MenuFlyout", UIA_ClassNamePropertyId)))
            return Favorite::Unknown;
        auto action = t.one(t.lcd, L"ActionButton");
        check_hresult(pattern<IUIAutomationInvokePattern>(action, UIA_InvokePatternId)->Invoke());
        for (int i = 0; i < 12; ++i) {
            Sleep(45);
            auto menus = t.find(t.root, L"MenuFlyout", UIA_ClassNamePropertyId);
            if (!count(menus))
                continue;
            if (count(menus) != 1)
                return Favorite::Unknown;
            auto menu = at(menus, 0);
            com_ptr<IUIAutomationTreeWalker> walker;
            check_hresult(t.ui->get_ControlViewWalker(walker.put()));
            Node host;
            check_hresult(walker->GetParentElement(menu.get(), host.put()));
            if (!host)
                return Favorite::Unknown;
            BSTR type{};
            check_hresult(host->get_CurrentClassName(&type));
            bool isPopup = type && std::wstring_view(type) == L"Popup";
            SysFreeString(type);
            if (!isPopup)
                return Favorite::Unknown;
            popup = pattern<IUIAutomationWindowPattern>(host, UIA_WindowPatternId);
            auto items = t.find(menu, L"ToggleMenuFlyoutItem", UIA_ClassNamePropertyId);
            const int length = count(items);
            if (!length)
                continue;
            for (int j = 0; j < length; ++j) {
                auto candidate = at(items, j);
                if (favoriteState(name(candidate), 1) == Favorite::Unknown)
                    continue;
                if (item)
                    return Favorite::Unknown;
                item = std::move(candidate);
            }
            if (!item)
                return Favorite::Unknown;
            toggle = pattern<IUIAutomationTogglePattern>(item, UIA_TogglePatternId);
            return state();
        }
        return Favorite::Unknown;
    }
};
} // namespace

Favorite playerFavorite(const Snapshot &s, FavoriteGuard &guard, uint64_t requested, bool add,
                        const std::function<bool()> &current) noexcept {
    bool submitted = false;
    try {
        if (!s.active || requested != s.epoch || !current())
            return Favorite::Unknown;
        PlayerWindow player{appleWindow()};
        if (!player.hwnd || !player.show() || !current())
            return Favorite::Unknown;
        Transport transport(player.hwnd);
        auto same = [&] { return current() && transport.matches(s) && current(); };
        if (!same())
            return Favorite::Unknown;
        {
            SongMenu menu(transport);
            auto state = menu.open();
            auto result = guard.run(s, requested, state, add, same, [&] {
                if (menu.state() != Favorite::Available || !current())
                    throw winrt::hresult_error(E_ABORT);
                submitted = true;
                winrt::check_hresult(menu.toggle->Toggle());
            });
            if (result != Favorite::Sent)
                return result;
            submitted = true;
        }
        // The menu may close as soon as it toggles. Reopen for readback only.
        return guard.verify(current, [&](int wait) {
            Sleep(wait);
            if (!same())
                return Favorite::Unknown;
            SongMenu check(transport);
            auto state = check.open();
            return same() ? state : Favorite::Unknown;
        });
    } catch (...) {
        return submitted ? Favorite::Sent : Favorite::Unknown;
    }
}
} // namespace lyrics
