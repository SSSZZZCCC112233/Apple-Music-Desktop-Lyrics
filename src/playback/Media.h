#include <windows.h>
#pragma once
#include "Session.h"
#include "overlay/Appearance.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <memory>
#include <atomic>
namespace lyrics {
using namespace winrt::Windows::Media::Control;
using Player = GlobalSystemMediaTransportControlsSession;
class Media {
    GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
    Player player{nullptr};
    std::shared_ptr<std::atomic_bool> dirty = std::make_shared<std::atomic_bool>(false);
    winrt::event_token token{};
    MediaEvent last{};
    uint64_t checked{};
    void detach();
    std::shared_ptr<std::atomic<Cover>> art = std::make_shared<std::atomic<Cover>>();
    bool requested{};

  public:
    MediaEvent poll();
    bool command(int id, int value);
    bool seekable() const;
    Cover cover(bool enabled);
    int volume(int permille = -1);
    bool pending() const { return dirty->load(); }
    std::shared_ptr<const std::atomic_bool> changes() const { return dirty; }
    ~Media() { detach(); }
};
} // namespace lyrics
