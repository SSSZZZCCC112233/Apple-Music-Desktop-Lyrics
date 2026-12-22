// QA-only. Analyze the Apple Music lyric rectangle without reading desktop pixels.
#include "lyrics/Reader.h"
#include "Reference.h"
#include <objbase.h>
#include <oleacc.h>
#include <UIAutomation.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <windows.graphics.capture.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <cstdio>
#include <stdexcept>
using namespace winrt;
using namespace winrt::Windows::Graphics;
using namespace winrt::Windows::Graphics::Capture;
using namespace winrt::Windows::Graphics::DirectX;
using Element = com_ptr<IUIAutomationElement>;

struct Capture {
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> ctx;
    com_ptr<ID3D11Texture2D> clip;
    Direct3D11CaptureFramePool frames{nullptr};
    GraphicsCaptureSession session{nullptr};
    int w{}, h{};
    RECT ext{};
    Capture(HWND hwnd) {
        auto interop = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        GraphicsCaptureItem item{nullptr};
        check_hresult(
            interop->CreateForWindow(hwnd, guid_of<GraphicsCaptureItem>(), put_abi(item)));
        check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                        D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                                        D3D11_SDK_VERSION, device.put(), nullptr, ctx.put()));
        auto gpu = device.as<IDXGIDevice>();
        com_ptr<::IInspectable> inspect;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(gpu.get(), inspect.put()));
        auto d = inspect.as<Direct3D11::IDirect3DDevice>();
        frames = Direct3D11CaptureFramePool::CreateFreeThreaded(
            d, DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, item.Size());
        session = frames.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);
        session.StartCapture();
    }
    ~Capture() {
        try {
            session.Close();
            frames.Close();
        } catch (...) {
        }
    }
    bool update(HWND hwnd, RECT area, bool &stationary) {
        auto frame = frames.TryGetNextFrame();
        if (!frame) {
            stationary = true;
            return false;
        }
        if (auto newer = frames.TryGetNextFrame())
            frame = std::move(newer);
        auto src =
            frame.Surface()
                .as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        com_ptr<ID3D11Texture2D> resource;
        check_hresult(src->GetInterface(__uuidof(ID3D11Texture2D), resource.put_void()));
        D3D11_TEXTURE2D_DESC desc{};
        resource->GetDesc(&desc);
        check_hresult(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &ext, sizeof(ext)));
        if (abs((ext.right - ext.left) - int(desc.Width)) > 1 ||
            abs((ext.bottom - ext.top) - int(desc.Height)) > 1)
            return false;
        RECT r = reference::region(ext, area, desc.Width, desc.Height);
        if (!r.right)
            return false;
        if (!clip || w != r.right - r.left || h != r.bottom - r.top) {
            w = r.right - r.left;
            h = r.bottom - r.top;
            desc.Width = w;
            desc.Height = h;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.MiscFlags = desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            clip = nullptr;
            check_hresult(device->CreateTexture2D(&desc, nullptr, clip.put()));
        }
        D3D11_BOX box{UINT(r.left), UINT(r.top), 0, UINT(r.right), UINT(r.bottom), 1};
        ctx->CopySubresourceRegion(clip.get(), 0, 0, 0, 0, resource.get(), 0, &box);
        return true;
    }
};
struct Observer {
    com_ptr<IUIAutomation> ui =
        create_instance<IUIAutomation>(CLSID_CUIAutomation8, CLSCTX_INPROC_SERVER);
    Element root, view;
    com_ptr<IUIAutomationScrollPattern> scroll;
    com_ptr<IUIAutomationRangeValuePattern> slider;
    com_ptr<IUIAutomationCondition> filter;
    com_ptr<IUIAutomationCacheRequest> cache;
    Element find(const wchar_t *id) {
        VARIANT v{};
        v.vt = VT_BSTR;
        v.bstrVal = SysAllocString(id);
        com_ptr<IUIAutomationCondition> cond;
        auto status = ui->CreatePropertyCondition(UIA_AutomationIdPropertyId, v, cond.put());
        VariantClear(&v);
        check_hresult(status);
        Element result;
        check_hresult(root->FindFirst(TreeScope_Descendants, cond.get(), result.put()));
        if (!result)
            throw hresult_error(E_FAIL);
        return result;
    }
    explicit Observer(HWND window) {
        check_hresult(ui->ElementFromHandle(window, root.put()));
        view = find(L"TimeBasedLyrics");
        view->GetCurrentPatternAs(UIA_ScrollPatternId, guid_of<IUIAutomationScrollPattern>(),
                                  scroll.put_void());
        check_hresult(find(L"LCDScrubber")
                          ->GetCurrentPatternAs(UIA_RangeValuePatternId,
                                                guid_of<IUIAutomationRangeValuePattern>(),
                                                slider.put_void()));
        VARIANT v{};
        v.vt = VT_I4;
        v.lVal = UIA_ButtonControlTypeId;
        check_hresult(ui->CreatePropertyCondition(UIA_ControlTypePropertyId, v, filter.put()));
        check_hresult(ui->CreateCacheRequest(cache.put()));
        check_hresult(cache->AddProperty(UIA_BoundingRectanglePropertyId));
    }
    void observe(HWND window, unsigned seconds, int seek, FILE *file) {
        const bool minimized = IsIconic(window) != 0;
        std::unique_ptr<Capture> screen;
        if (!minimized)
            screen = std::make_unique<Capture>(window);
        if (seek >= 0)
            check_hresult(slider->SetValue(seek));
        uint64_t start = GetTickCount64();
        int n = 0;
        fprintf(file, "ms,pos,index,y,contrast\n");
        reference::LastSample last;
        RECT previous{};
        while (GetTickCount64() - start < 1000ull * seconds) {
            auto now = GetTickCount64();
            if ((IsIconic(window) != 0) != minimized)
                throw hresult_error(E_ABORT);
            double pos{};
            check_hresult(slider->get_CurrentValue(&pos));
            int best = -1, y = -1, peak = -1;
            if (screen) {
                RECT area{};
                check_hresult(view->get_CurrentBoundingRectangle(&area));
                double percent = -1;
                if (scroll && FAILED(scroll->get_CurrentVerticalScrollPercent(&percent)))
                    percent = -1;
                bool stationary = false;
                if (screen->update(window, area, stationary)) {
                    com_ptr<IUIAutomationElementArray> rows;
                    check_hresult(view->FindAllBuildCache(TreeScope_Descendants, filter.get(),
                                                          cache.get(), rows.put()));
                    D3D11_MAPPED_SUBRESOURCE memory{};
                    check_hresult(
                        screen->ctx->Map(screen->clip.get(), 0, D3D11_MAP_READ, 0, &memory));
                    int count = 0;
                    rows->get_Length(&count);
                    for (int i = 0; i < count; i++) {
                        Element row;
                        RECT rect{};
                        if (FAILED(rows->GetElement(i, row.put())) ||
                            FAILED(row->get_CachedBoundingRectangle(&rect)))
                            continue;
                        int top = rect.top - area.top;
                        int c = reference::contrast(static_cast<unsigned *>(memory.pData),
                                                    memory.RowPitch / 4, screen->w,
                                                    reference::lyricHeight(screen->h, percent), top,
                                                    rect.bottom - area.top);
                        if (c > peak) {
                            best = i;
                            y = top;
                            peak = c;
                        }
                    }
                    screen->ctx->Unmap(screen->clip.get(), 0);
                    if (peak >= 70)
                        n++;
                    last.record(now, {best, y, peak}, percent);
                } else if (stationary && EqualRect(&area, &previous)) {
                    auto saved = last.at(now, percent);
                    if (saved.row < 0)
                        last.record(now, {});
                    best = saved.row;
                    y = saved.y;
                    peak = saved.contrast;
                } else
                    last.record(now, {});
                previous = area;
            }
            fprintf(file, "%llu,%.0f,%d,%d,%d\n", now, pos, best, y, peak);
            Sleep(20);
        }
        printf("independent samples=%d minimized=%d\n", n, minimized);
        if (!minimized && !n)
            throw hresult_error(E_FAIL);
    }
};
int wmain(int argc, wchar_t **argv) {
    if (argc != 4)
        return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    init_apartment();
    auto window = lyrics::appleWindow();
    if (!window)
        return 3;
    FILE *out{};
    if (_wfopen_s(&out, argv[3], L"wx"))
        return 4;
    try {
        Observer probe(window);
        probe.observe(window, std::clamp(_wtoi(argv[1]), 1, 240), _wtoi(argv[2]), out);
        fclose(out);
        return 0;
    } catch (...) {
        printf("Reference error %08x\n", unsigned(to_hresult()));
        fclose(out);
        return 5;
    }
}
