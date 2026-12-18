#pragma once
namespace lyrics {
inline int decodePermission(char c) { return c == '1' ? 1 : c == '0' ? 0 : -1; }
inline bool onManualInput(unsigned now, unsigned input, bool inside, bool active) {
    return inside && active && now - input < 140;
}
struct PanelState {
    bool open{}, minimized{}, manual{}, owned{}, hidden{}, requiresActivation{};
    int permission{-1};
};
enum class Action { AskOnce, Leave, OpenInBackground, Open, Restore };
inline Action decidePanel(const PanelState &p) {
    if (p.manual || p.requiresActivation)
        return Action::Leave;
    if (p.hidden)
        return p.open && p.owned ? Action::Restore : Action::Leave;
    if (p.open && p.owned && !p.minimized && p.permission == 0)
        return Action::Restore;
    if (p.open)
        return Action::Leave;
    if (p.minimized)
        return Action::OpenInBackground;
    if (p.permission < 0)
        return Action::AskOnce;
    return p.permission == 1 ? Action::Open : Action::Leave;
}
} // namespace lyrics
