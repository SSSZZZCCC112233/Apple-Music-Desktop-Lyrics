#include <windows.h>
#pragma once
#include "Session.h"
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
    std::shared_ptr<std::atomic_int> tint = std::make_shared<std::atomic_int>(-1);
    bool requested{};

  public:
    MediaEvent poll();
    bool command(int id, int value);
    bool seekable() const;
    int cover(bool enabled);
    bool pending() const { return dirty->load(); }
    ~Media() { detach(); }
};
} // namespace lyrics
