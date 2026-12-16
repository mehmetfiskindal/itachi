#include "live_common.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

constexpr UINT_PTR kTimerRender = 1;
constexpr UINT_PTR kTimerPreviewWatch = 2;
constexpr ULONGLONG kGraceMs = 600;
constexpr int kMoveThresholdPx = 8;

struct SaverWindow {
    HWND hwnd = nullptr;
    RECT bounds{};
    live::ComPtr<IDXGISwapChain1> swapChain;
};

struct SaverContext {
    live::VideoEngine video;
    std::vector<SaverWindow> windows;
    bool previewMode = false;
    HWND previewParent = nullptr;
    ULONGLONG startTick = 0;
    bool hasInitialMouse = false;
    POINT initialMouse{};
    bool exiting = false;

    bool PastGrace() const {
        return (GetTickCount64() - startTick) >= kGraceMs;
    }

    void RequestExit() {
        if (exiting) return;
        exiting = true;
        for (SaverWindow& w : windows) {
            if (w.hwnd && IsWindow(w.hwnd)) {
                DestroyWindow(w.hwnd);
            }
        }
        PostQuitMessage(0);
    }

    void RenderAll() {
        video.TickVideoFrame();
        for (SaverWindow& w : windows) {
            if (!w.swapChain) continue;
            live::ComPtr<ID3D11Texture2D> backBuffer;
            if (FAILED(w.swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.ReleaseAndGetAddressOf())))) {
                continue;
            }
            live::ComPtr<ID3D11RenderTargetView> rtv;
            if (SUCCEEDED(video.Device()->CreateRenderTargetView(backBuffer.Get(), nullptr, rtv.ReleaseAndGetAddressOf()))) {
                const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
                video.Context()->ClearRenderTargetView(rtv.Get(), black);
            }
            RECT client{};
            GetClientRect(w.hwnd, &client);
            video.BlitCurrentFrame(backBuffer.Get(), client);
            w.swapChain->Present(1, 0);
        }
    }

    void SyncPreviewSize() {
        if (!previewMode || !previewParent || windows.empty()) return;
        if (!IsWindow(previewParent)) {
            RequestExit();
            return;
        }
        RECT pr{};
        if (GetClientRect(previewParent, &pr)) {
            int w = std::max<int>(1, pr.right - pr.left);
            int h = std::max<int>(1, pr.bottom - pr.top);
            RECT cur{};
            GetClientRect(windows[0].hwnd, &cur);
            if ((cur.right - cur.left) != w || (cur.bottom - cur.top) != h) {
                MoveWindow(windows[0].hwnd, 0, 0, w, h, TRUE);
                if (windows[0].swapChain) {
                    video.ResizeSwapChain(windows[0].swapChain.Get(), static_cast<UINT>(w), static_cast<UINT>(h));
                }
            }
        }
    }
};

LRESULT CALLBACK SaverWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<SaverContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return 0;
    }
    case WM_TIMER:
        if (!ctx) return 0;
        if (wParam == kTimerRender) {
            ctx->RenderAll();
        } else if (wParam == kTimerPreviewWatch) {
            ctx->SyncPreviewSize();
        }
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        if (ctx && !ctx->previewMode && ctx->PastGrace()) {
            ctx->RequestExit();
        }
        return 0;
    case WM_MOUSEMOVE:
        if (ctx && !ctx->previewMode) {
            POINT pt{};
            GetCursorPos(&pt);
            if (!ctx->PastGrace() || !ctx->hasInitialMouse) {
                ctx->initialMouse = pt;
                ctx->hasInitialMouse = true;
            } else {
                int dx = std::abs(pt.x - ctx->initialMouse.x);
                int dy = std::abs(pt.y - ctx->initialMouse.y);
                if (dx >= kMoveThresholdPx || dy >= kMoveThresholdPx) {
                    ctx->RequestExit();
                }
            }
        }
        return 0;
    case WM_SETCURSOR:
        if (ctx && !ctx->previewMode) {
            SetCursor(nullptr);
            return TRUE;
        }
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_DESTROY:
        if (ctx && !ctx->exiting) {
            ctx->RequestExit();
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowConfigDialog(const std::wstring& videoPath) {
    std::wstring info;
    if (videoPath.empty()) {
        info = L"Aktif video bulunamadı.\n\nVideo dosyasını aşağıdaki klasöre 'video.mp4' adıyla koyabilirsiniz:\n" +
               live::GetDefaultDataDir();
    } else {
        info = L"Aktif video:\n" + videoPath + L"\n\nVeri klasörünü açmak ister misiniz?";
    }

    int res = MessageBoxW(nullptr, info.c_str(), L"Live Screen Saver Ayarları", MB_YESNO | MB_ICONINFORMATION);
    if (res == IDYES) {
        std::wstring dir = live::GetDefaultDataDir();
        if (!videoPath.empty()) {
            size_t pos = videoPath.find_last_of(L"\\/");
            if (pos != std::wstring::npos) dir = videoPath.substr(0, pos);
        }
        CreateDirectoryW(dir.c_str(), nullptr);
        ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    live::EnableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    wchar_t mode = L's';
    HWND previewHwnd = nullptr;
    std::wstring explicitVideo;

    for (int i = 1; i < argc; ++i) {
        std::wstring raw = argv[i];
        if (raw.empty()) continue;

        if (live::EqualsIgnoreCase(raw, L"--video") && i + 1 < argc) {
            explicitVideo = argv[++i];
            continue;
        }
        if (live::EqualsIgnoreCase(raw, L"--help") || live::EqualsIgnoreCase(raw, L"-h")) {
            live::AttachParentConsoleIfNeeded();
            std::printf("Usage: Live.scr [/s | /p <HWND> | /c] [--video <path>]\n");
            LocalFree(argv);
            CoUninitialize();
            return 0;
        }

        if ((raw[0] == L'/' || raw[0] == L'-') && raw.size() >= 2) {
            wchar_t flag = static_cast<wchar_t>(towlower(raw[1]));
            if (flag == L's') {
                mode = L's';
            } else if (flag == L'c') {
                mode = L'c';
            } else if (flag == L'p') {
                mode = L'p';
                std::wstring hwndText;
                if (raw.size() > 3 && (raw[2] == L':' || raw[2] == L'=')) {
                    hwndText = raw.substr(3);
                } else if (i + 1 < argc) {
                    hwndText = argv[++i];
                }
                if (!hwndText.empty()) {
                    unsigned long long val = _wcstoui64(hwndText.c_str(), nullptr, 10);
                    previewHwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(val));
                }
            }
        }
    }
    if (argv) LocalFree(argv);

    std::wstring videoPath = live::ResolveVideoPath(explicitVideo);
    if (mode == L'c') {
        ShowConfigDialog(videoPath);
        CoUninitialize();
        return 0;
    }

    if (videoPath.empty()) {
        if (mode == L's') {
            std::wstring msg = L"Live ekran koruyucu için video dosyası bulunamadı.\nVideo konumu: " + live::GetDefaultDataDir();
            MessageBoxW(nullptr, msg.c_str(), L"Live Screen Saver", MB_OK | MB_ICONWARNING);
        }
        CoUninitialize();
        return 1;
    }

    SaverContext ctx;
    ctx.startTick = GetTickCount64();
    ctx.previewMode = (mode == L'p');
    ctx.previewParent = previewHwnd;

    if (ctx.previewMode && (!previewHwnd || !IsWindow(previewHwnd))) {
        CoUninitialize();
        return 0;
    }

    std::wstring err;
    if (!ctx.video.Initialize(videoPath, true, &err)) {
        if (!ctx.previewMode) {
            MessageBoxW(nullptr, err.c_str(), L"Live Screen Saver", MB_OK | MB_ICONERROR);
        }
        CoUninitialize();
        return 1;
    }

    WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
    wc.lpfnWndProc = SaverWndProc;
    wc.hInstance = hInstance;
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = L"LiveScreenSaverClass";
    RegisterClassExW(&wc);

    if (ctx.previewMode) {
        RECT pr{};
        GetClientRect(previewHwnd, &pr);
        int w = std::max<int>(1, pr.right - pr.left);
        int h = std::max<int>(1, pr.bottom - pr.top);

        SaverWindow sw;
        sw.bounds = pr;
        sw.hwnd = CreateWindowExW(
            0,
            wc.lpszClassName,
            L"Live Preview",
            WS_CHILD | WS_VISIBLE,
            0,
            0,
            w,
            h,
            previewHwnd,
            nullptr,
            hInstance,
            &ctx);
        if (!sw.hwnd) {
            ctx.video.Shutdown();
            CoUninitialize();
            return 1;
        }
        ctx.video.CreateSwapChain(sw.hwnd, static_cast<UINT>(w), static_cast<UINT>(h), sw.swapChain);
        ctx.windows.push_back(std::move(sw));
        SetTimer(ctx.windows[0].hwnd, kTimerRender, 33, nullptr);
        SetTimer(ctx.windows[0].hwnd, kTimerPreviewWatch, 250, nullptr);
    } else {
        ShowCursor(FALSE);
        std::vector<live::MonitorRect> monitors = live::EnumerateMonitors();
        for (const live::MonitorRect& mon : monitors) {
            int w = std::max<int>(1, mon.physical.right - mon.physical.left);
            int h = std::max<int>(1, mon.physical.bottom - mon.physical.top);
            SaverWindow sw;
            sw.bounds = mon.physical;
            sw.hwnd = CreateWindowExW(
                WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                wc.lpszClassName,
                L"Live Screen Saver",
                WS_POPUP | WS_VISIBLE,
                mon.physical.left,
                mon.physical.top,
                w,
                h,
                nullptr,
                nullptr,
                hInstance,
                &ctx);
            if (!sw.hwnd) continue;
            ctx.video.CreateSwapChain(sw.hwnd, static_cast<UINT>(w), static_cast<UINT>(h), sw.swapChain);
            ShowWindow(sw.hwnd, SW_SHOW);
            ctx.windows.push_back(std::move(sw));
        }

        if (ctx.windows.empty()) {
            ShowCursor(TRUE);
            ctx.video.Shutdown();
            CoUninitialize();
            return 1;
        }

        SetForegroundWindow(ctx.windows[0].hwnd);
        SetTimer(ctx.windows[0].hwnd, kTimerRender, 16, nullptr);
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (!ctx.previewMode) {
        ShowCursor(TRUE);
    }
    for (SaverWindow& w : ctx.windows) {
        w.swapChain.Reset();
    }
    ctx.video.Shutdown();
    CoUninitialize();
    return 0;
}
