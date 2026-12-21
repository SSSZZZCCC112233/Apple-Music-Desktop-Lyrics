#include "Media.h"
#include "lyrics/Reader.h"
#include <algorithm>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Graphics.Imaging.h>
namespace lyrics {
void Media::detach() {
    try {
        if (player && token.value)
            player.MediaPropertiesChanged(token);
    } catch (...) {
    }
    player = nullptr;
    token = {};
    last = {};
    requested = false;
    dirty->store(false);
}
MediaEvent Media::poll() {
    uint64_t now = GetTickCount64();
    if (!manager)
        manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
    if (!player || now - checked > 1500) {
        checked = now;
        Player candidate{nullptr};
        for (auto s : manager.GetSessions()) {
            if (s.SourceAppUserModelId() == L"AppleInc.AppleMusicWin_nzyj5cx40ttqa!App") {
                candidate = s;
                break;
            }
        }
        if (!candidate) {
            detach();
            return {};
        }
        if (!player || player.GetPlaybackInfo().PlaybackStatus() ==
                           GlobalSystemMediaTransportControlsSessionPlaybackStatus::Closed) {
            detach();
            player = candidate;
            token =
                player.MediaPropertiesChanged([flag = dirty](auto &&, auto &&) { flag->store(true); });
            dirty->store(true);
        }
    }
    last.newItem = dirty->exchange(false);
    if (last.newItem) {
        requested = false;
        art = std::make_shared<std::atomic<Cover>>();
    }
    if (last.newItem || last.title.empty()) {
        auto props = player.TryGetMediaPropertiesAsync().get();
        last.app = player.SourceAppUserModelId().c_str();
        last.title = props.Title().c_str();
        last.artist = props.Artist().c_str();
        last.album = props.AlbumTitle().c_str();
    }
    auto tl = player.GetTimelineProperties();
    last.duration = tl.EndTime().count() / 10000;
    last.position = tl.Position().count() / 10000;
    last.tick = GetTickCount64();
    auto utc = winrt::clock::now().time_since_epoch().count();
    auto updated = tl.LastUpdatedTime().time_since_epoch().count();
    last.age = (utc - updated) / 10000;
    last.playing = player.GetPlaybackInfo().PlaybackStatus() ==
                   GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
    return last;
}

static int sessionVolume(int permille) {
    DWORD pid{};
    auto hwnd = appleWindow();
    if (!hwnd)
        return -1;
    GetWindowThreadProcessId(hwnd, &pid);
    auto dev = winrt::create_instance<IMMDeviceEnumerator>(__uuidof(MMDeviceEnumerator));
    winrt::com_ptr<IMMDevice> endpoint;
    winrt::check_hresult(dev->GetDefaultAudioEndpoint(eRender, eMultimedia, endpoint.put()));
    winrt::com_ptr<IAudioSessionManager2> manager;
    winrt::check_hresult(
        endpoint->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, manager.put_void()));
    winrt::com_ptr<IAudioSessionEnumerator> sessions;
    winrt::check_hresult(manager->GetSessionEnumerator(sessions.put()));
    int count{};
    sessions->GetCount(&count);
    for (int i = 0; i < count; ++i) {
        winrt::com_ptr<IAudioSessionControl> ctrl;
        if (FAILED(sessions->GetSession(i, ctrl.put())))
            continue;
        DWORD owner{};
        auto detail = ctrl.try_as<IAudioSessionControl2>();
        if (!detail || detail->GetProcessId(&owner) != S_OK || owner != pid)
            continue;
        auto vol = ctrl.try_as<ISimpleAudioVolume>();
        float value{};
        if (vol && SUCCEEDED(vol->GetMasterVolume(&value))) {
            if (permille >= 0) {
                value = std::clamp(permille, 0, 1000) / 1000.f;
                if (FAILED(vol->SetMasterVolume(value, nullptr)))
                    return -1;
            }
            return int(std::lround(value * 1000));
        }
    }
    return -1;
}
int Media::volume(int permille) {
    try {
        if (player && !dirty->load())
            return sessionVolume(permille);
    } catch (...) {
    }
    return -1;
}
bool Media::seekable() const {
    try {
        return player && player.GetPlaybackInfo().Controls().IsPlaybackPositionEnabled();
    } catch (...) {
        return false;
    }
}
bool Media::command(int id, int value) {
    try {
        if (!player || dirty->load())
            return false;
        switch (id) {
        case 0:
            return player.TrySkipPreviousAsync().get();
        case 1:
            return player.TryTogglePlayPauseAsync().get();
        case 2:
            return player.TrySkipNextAsync().get();
        case 6:
            return seekable() && last.duration > 0 &&
                   player.TryChangePlaybackPositionAsync(last.duration * std::clamp(value, 0, 1000) * 10)
                       .get();
        }
    } catch (...) {
    }
    return false;
}
static winrt::fire_and_forget readCover(Player source, std::shared_ptr<std::atomic<Cover>> output) {
    try {
        co_await winrt::resume_background();
        using namespace winrt::Windows::Graphics::Imaging;
        auto props = co_await source.TryGetMediaPropertiesAsync();
        if (!props.Thumbnail())
            co_return;
        auto stream = co_await props.Thumbnail().OpenReadAsync();
        if (stream.Size() > 8388608)
            co_return;
        auto decoder = co_await BitmapDecoder::CreateAsync(stream);
        if (decoder.PixelWidth() > 4096 || decoder.PixelHeight() > 4096)
            co_return;
        BitmapTransform tx;
        tx.ScaledWidth(Artwork::edge);
        tx.ScaledHeight(Artwork::edge);
        auto data = co_await decoder.GetPixelDataAsync(BitmapPixelFormat::Rgba8, BitmapAlphaMode::Ignore,
                                                       tx, ExifOrientationMode::IgnoreExifOrientation,
                                                       ColorManagementMode::DoNotColorManage);
        auto pixels = data.DetachPixelData();
        auto result = std::make_shared<Artwork>();
        if (pixels.size() != result->bgra.size())
            co_return;
        result->color = albumTone({pixels.data(), pixels.size()});
        for (uint32_t i = 0; i < pixels.size(); i += 4) {
            result->bgra[i] = pixels[i + 2];
            result->bgra[i + 1] = pixels[i + 1];
            result->bgra[i + 2] = pixels[i];
            result->bgra[i + 3] = 255;
        }
        // Old requests have a different output slot, never overwrite the new track.
        output->store(result);
    } catch (...) {
    }
}
Cover Media::cover(bool enabled) {
    if (!enabled || !player)
        return {};
    if (!requested) {
        requested = true;
        readCover(player, art);
    }
    return art->load();
}
} // namespace lyrics
