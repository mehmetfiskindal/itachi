#include "live_common.hpp"

#include <dwrite_3.h>
#include <dwmapi.h>

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace {

constexpr UINT_PTR kTimerRender = 1;
constexpr UINT_PTR kTimerCursor = 2;
constexpr UINT kCursorHideMs = 1500;

struct HudAppState {
    HWND hwnd = nullptr;
    live::VideoEngine video;
    live::ComPtr<IDXGISwapChain1> swapChain;
    live::ComPtr<ID2D1Factory1> d2dFactory;
    live::ComPtr<ID2D1Device> d2dDevice;
    live::ComPtr<ID2D1DeviceContext> d2dContext;
    live::ComPtr<ID2D1Bitmap1> d2dTarget;
    live::ComPtr<IDWriteFactory> dwriteFactory;
    live::ComPtr<IDWriteFontCollection1> customFonts;
    live::ComPtr<IDWriteTextFormat> eyebrowFmt;
    live::ComPtr<IDWriteTextFormat> clockFmt;
    live::ComPtr<IDWriteTextFormat> hintFmt;
    live::ComPtr<ID2D1SolidColorBrush> bgBrush;
    live::ComPtr<ID2D1SolidColorBrush> borderBrush;
    live::ComPtr<ID2D1SolidColorBrush> eyebrowBrush;
    live::ComPtr<ID2D1SolidColorBrush> clockBrush;
    live::ComPtr<ID2D1SolidColorBrush> hintBrush;

    bool hudVisible = true;
    bool isFullscreen = true;
    bool cursorHidden = false;
    WINDOWPLACEMENT savedPlacement{ sizeof(WINDOWPLACEMENT) };
    UINT width = 1280;
    UINT height = 720;
    std::wstring lastClock;

    bool InitDirect2D() {
        D2D1_FACTORY_OPTIONS opts{};
        if (FAILED(D2D1CreateFactory(
                D2D1_FACTORY_TYPE_SINGLE_THREADED,
                __uuidof(ID2D1Factory1),
                &opts,
                reinterpret_cast<void**>(d2dFactory.ReleaseAndGetAddressOf())))) {
            return false;
        }

        live::ComPtr<IDXGIDevice> dxgiDevice;
        if (FAILED(video.Device()->QueryInterface(IID_PPV_ARGS(dxgiDevice.ReleaseAndGetAddressOf())))) {
            return false;
        }
        if (FAILED(d2dFactory->CreateDevice(dxgiDevice.Get(), d2dDevice.ReleaseAndGetAddressOf()))) {
            return false;
        }
        if (FAILED(d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, d2dContext.ReleaseAndGetAddressOf()))) {
            return false;
        }

        d2dContext->CreateSolidColorBrush(D2D1::ColorF(8.0f / 255.0f, 6.0f / 255.0f, 8.0f / 255.0f, 0.45f), bgBrush.ReleaseAndGetAddressOf());
        d2dContext->CreateSolidColorBrush(D2D1::ColorF(220.0f / 255.0f, 38.0f / 255.0f, 38.0f / 255.0f, 0.35f), borderBrush.ReleaseAndGetAddressOf());
        d2dContext->CreateSolidColorBrush(D2D1::ColorF(0xEF4444, 1.0f), eyebrowBrush.ReleaseAndGetAddressOf());
        d2dContext->CreateSolidColorBrush(D2D1::ColorF(0xF8FAFC, 1.0f), clockBrush.ReleaseAndGetAddressOf());
        d2dContext->CreateSolidColorBrush(D2D1::ColorF(0xF8FAFC, 0.65f), hintBrush.ReleaseAndGetAddressOf());

        if (FAILED(DWriteCreateFactory(
                DWRITE_FACTORY_TYPE_SHARED,
                __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown**>(dwriteFactory.ReleaseAndGetAddressOf())))) {
            return false;
        }

        std::wstring fontFamily = L"Segoe UI";
        IDWriteFontCollection* fontColl = nullptr;
        std::wstring interPath = live::FindInterFontPath();
        if (!interPath.empty()) {
            live::ComPtr<IDWriteFactory5> factory5;
            if (SUCCEEDED(dwriteFactory.As(factory5))) {
                live::ComPtr<IDWriteFontFile> fontFile;
                live::ComPtr<IDWriteFontSetBuilder1> builder;
                live::ComPtr<IDWriteFontSet> fontSet;
                if (SUCCEEDED(factory5->CreateFontFileReference(interPath.c_str(), nullptr, fontFile.ReleaseAndGetAddressOf())) &&
                    SUCCEEDED(factory5->CreateFontSetBuilder(builder.ReleaseAndGetAddressOf())) &&
                    SUCCEEDED(builder->AddFontFile(fontFile.Get())) &&
                    SUCCEEDED(builder->CreateFontSet(fontSet.ReleaseAndGetAddressOf())) &&
                    SUCCEEDED(factory5->CreateFontCollectionFromFontSet(fontSet.Get(), customFonts.ReleaseAndGetAddressOf()))) {
                    fontFamily = L"Inter";
                    fontColl = customFonts.Get();
                }
            }
        }

        dwriteFactory->CreateTextFormat(
            fontFamily.c_str(),
            fontColl,
            DWRITE_FONT_WEIGHT_SEMI_BOLD,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            11.0f,
            L"tr-TR",
            eyebrowFmt.ReleaseAndGetAddressOf());

        dwriteFactory->CreateTextFormat(
            fontFamily.c_str(),
            fontColl,
            DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            52.0f,
            L"tr-TR",
            clockFmt.ReleaseAndGetAddressOf());

        dwriteFactory->CreateTextFormat(
            fontFamily.c_str(),
            fontColl,
            DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            12.0f,
            L"tr-TR",
            hintFmt.ReleaseAndGetAddressOf());

        return RebuildRenderTarget();
    }

    bool RebuildRenderTarget() {
        if (!d2dContext || !swapChain) return false;
        d2dContext->SetTarget(nullptr);
        d2dTarget.Reset();

        live::ComPtr<IDXGISurface> surface;
        if (FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(surface.ReleaseAndGetAddressOf())))) {
            return false;
        }

        float dpi = 96.0f;
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32) {
            using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
            auto fn = reinterpret_cast<GetDpiForWindowFn>(
                reinterpret_cast<void*>(GetProcAddress(user32, "GetDpiForWindow")));
            if (fn && hwnd) {
                UINT winDpi = fn(hwnd);
                if (winDpi > 0) dpi = static_cast<float>(winDpi);
            }
        }

        D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            dpi,
            dpi);

        if (FAILED(d2dContext->CreateBitmapFromDxgiSurface(surface.Get(), &props, d2dTarget.ReleaseAndGetAddressOf()))) {
            return false;
        }
        d2dContext->SetTarget(d2dTarget.Get());
        d2dContext->SetDpi(dpi, dpi);
        return true;
    }

    void Resize(UINT newW, UINT newH) {
        if (newW == 0 || newH == 0 || !swapChain) return;
        width = newW;
        height = newH;
        if (d2dContext) {
            d2dContext->SetTarget(nullptr);
        }
        d2dTarget.Reset();
        video.ResizeSwapChain(swapChain.Get(), width, height);
        RebuildRenderTarget();
    }

    static std::wstring FormatClock() {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        wchar_t buf[16];
        swprintf_s(buf, L"%02u:%02u", st.wHour, st.wMinute);
        return buf;
    }

    void DrawHud() {
        if (!hudVisible || !d2dContext || !d2dTarget || !eyebrowFmt || !clockFmt || !hintFmt) return;

        D2D1_SIZE_F dipSize = d2dContext->GetSize();
        const float marginX = 48.0f;
        const float marginY = 40.0f;
        const float padX = 22.0f;
        const float padY = 16.0f;

        const std::wstring eyebrowText = L"L I V E   W A L L P A P E R";
        const std::wstring clockText = FormatClock();
        const std::wstring hintText = L"ESC çıkış · M ses · SPACE duraklat · F tam ekran · tıkla HUD gizle";

        live::ComPtr<IDWriteTextLayout> eyebrowLayout;
        live::ComPtr<IDWriteTextLayout> clockLayout;
        live::ComPtr<IDWriteTextLayout> hintLayout;

        dwriteFactory->CreateTextLayout(eyebrowText.c_str(), static_cast<UINT32>(eyebrowText.size()), eyebrowFmt.Get(), 800.0f, 40.0f, eyebrowLayout.ReleaseAndGetAddressOf());
        dwriteFactory->CreateTextLayout(clockText.c_str(), static_cast<UINT32>(clockText.size()), clockFmt.Get(), 400.0f, 100.0f, clockLayout.ReleaseAndGetAddressOf());
        dwriteFactory->CreateTextLayout(hintText.c_str(), static_cast<UINT32>(hintText.size()), hintFmt.Get(), 900.0f, 40.0f, hintLayout.ReleaseAndGetAddressOf());

        DWRITE_TEXT_METRICS m1{}, m2{}, m3{};
        eyebrowLayout->GetMetrics(&m1);
        clockLayout->GetMetrics(&m2);
        hintLayout->GetMetrics(&m3);

        const float gap1 = 4.0f;
        const float gap2 = 6.0f;
        const float contentW = std::max({ m1.widthIncludingTrailingWhitespace, m2.widthIncludingTrailingWhitespace, m3.widthIncludingTrailingWhitespace });
        const float contentH = m1.height + gap1 + m2.height + gap2 + m3.height;

        const float cardW = contentW + padX * 2.0f;
        const float cardH = contentH + padY * 2.0f;
        const float cardLeft = marginX;
        const float cardBottom = dipSize.height - marginY;
        const float cardTop = std::max(12.0f, cardBottom - cardH);

        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(
            D2D1::RectF(cardLeft, cardTop, cardLeft + cardW, cardTop + cardH),
            12.0f,
            12.0f);

        d2dContext->BeginDraw();
        d2dContext->FillRoundedRectangle(rr, bgBrush.Get());
        d2dContext->DrawRoundedRectangle(rr, borderBrush.Get(), 1.0f);

        float x = cardLeft + padX;
        float y = cardTop + padY;
        d2dContext->DrawTextLayout(D2D1::Point2F(x, y), eyebrowLayout.Get(), eyebrowBrush.Get());
        y += m1.height + gap1;
        d2dContext->DrawTextLayout(D2D1::Point2F(x, y), clockLayout.Get(), clockBrush.Get());
        y += m2.height + gap2;
        d2dContext->DrawTextLayout(D2D1::Point2F(x, y), hintLayout.Get(), hintBrush.Get());
        d2dContext->EndDraw();
    }

    void RenderFrame() {
        if (!swapChain) return;

        video.TickVideoFrame();

        live::ComPtr<ID3D11Texture2D> backBuffer;
        if (FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.ReleaseAndGetAddressOf())))) {
            return;
        }

        // Clear to black before video blit (also covers initial frames before first decoded frame)
        live::ComPtr<ID3D11RenderTargetView> rtv;
        if (SUCCEEDED(video.Device()->CreateRenderTargetView(backBuffer.Get(), nullptr, rtv.ReleaseAndGetAddressOf()))) {
            const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
            video.Context()->ClearRenderTargetView(rtv.Get(), black);
        }

        RECT dest{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
        video.BlitCurrentFrame(backBuffer.Get(), dest);

        DrawHud();
        swapChain->Present(1, 0);
    }

    void SetFullscreen(bool fullscreen) {
        isFullscreen = fullscreen;
        LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        if (fullscreen) {
            GetWindowPlacement(hwnd, &savedPlacement);
            MONITORINFO mi{ sizeof(MONITORINFO) };
            GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
            SetWindowLongPtrW(hwnd, GWL_STYLE, style & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW));
            SetWindowPos(
                hwnd,
                HWND_TOP,
                mi.rcMonitor.left,
                mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_NOOWNERZORDER | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        } else {
            SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
            if (savedPlacement.rcNormalPosition.right > savedPlacement.rcNormalPosition.left) {
                SetWindowPlacement(hwnd, &savedPlacement);
            } else {
                SetWindowPos(hwnd, HWND_NOTOPMOST, 120, 80, 1280, 720, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
            }
            SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
    }

    void ShowCursorIfHidden() {
        if (cursorHidden) {
            ShowCursor(TRUE);
            cursorHidden = false;
        }
        SetTimer(hwnd, kTimerCursor, kCursorHideMs, nullptr);
    }

    void HideCursorIfVisible() {
        if (!cursorHidden) {
            ShowCursor(FALSE);
            cursorHidden = true;
        }
    }
};

LRESULT CALLBACK HudWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* app = reinterpret_cast<HudAppState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return 0;
    }
    case WM_SIZE:
        if (app && wParam != SIZE_MINIMIZED) {
            app->Resize(LOWORD(lParam), HIWORD(lParam));
        }
        return 0;
    case WM_TIMER:
        if (!app) return 0;
        if (wParam == kTimerRender) {
            app->RenderFrame();
        } else if (wParam == kTimerCursor) {
            KillTimer(hwnd, kTimerCursor);
            app->HideCursorIfVisible();
        }
        return 0;
    case WM_KEYDOWN:
        if (!app) return 0;
        if (wParam == VK_ESCAPE || wParam == 'Q') {
            DestroyWindow(hwnd);
            return 0;
        }
        if (wParam == 'M') {
            app->video.SetMuted(!app->video.IsMuted());
            return 0;
        }
        if (wParam == VK_SPACE) {
            if (app->video.IsPaused()) {
                app->video.Play();
            } else {
                app->video.Pause();
            }
            return 0;
        }
        if (wParam == 'F') {
            app->SetFullscreen(!app->isFullscreen);
            return 0;
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (app) {
            app->hudVisible = !app->hudVisible;
            app->RenderFrame();
        }
        return 0;
    case WM_MOUSEMOVE:
        if (app) {
            app->ShowCursorIfHidden();
        }
        return 0;
    case WM_SETCURSOR:
        if (app && LOWORD(lParam) == HTCLIENT && app->cursorHidden) {
            SetCursor(nullptr);
            return TRUE;
        }
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_DESTROY:
        if (app) {
            KillTimer(hwnd, kTimerRender);
            KillTimer(hwnd, kTimerCursor);
            app->ShowCursorIfHidden();
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    live::EnableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring explicitVideo;
    bool startWindowed = false;

    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if ((live::EqualsIgnoreCase(arg, L"--video") || live::EqualsIgnoreCase(arg, L"-v")) && i + 1 < argc) {
            explicitVideo = argv[++i];
        } else if (live::EqualsIgnoreCase(arg, L"--windowed")) {
            startWindowed = true;
        } else if (live::EqualsIgnoreCase(arg, L"--help") || live::EqualsIgnoreCase(arg, L"-h")) {
            live::AttachParentConsoleIfNeeded();
            std::printf("Usage: LiveApp.exe [--video <path>] [--windowed]\n");
            LocalFree(argv);
            CoUninitialize();
            return 0;
        } else if (!arg.empty() && arg[0] != L'-' && explicitVideo.empty()) {
            explicitVideo = arg;
        }
    }
    if (argv) LocalFree(argv);

    std::wstring videoPath = live::ResolveVideoPath(explicitVideo);
    if (videoPath.empty()) {
        MessageBoxW(
            nullptr,
            L"Video dosyası bulunamadı.\n\nassets\\video.mp4 ekleyin, LIVE_VIDEO ortam değişkenini ayarlayın veya\n%LOCALAPPDATA%\\Live\\video.mp4 konumuna bir video yerleştirin.",
            L"Live",
            MB_OK | MB_ICONWARNING);
        CoUninitialize();
        return 1;
    }

    HudAppState state;
    std::wstring err;
    if (!state.video.Initialize(videoPath, true, &err)) {
        MessageBoxW(nullptr, err.c_str(), L"Live", MB_OK | MB_ICONERROR);
        CoUninitialize();
        return 1;
    }

    WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
    wc.lpfnWndProc = HudWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = live::CreateLiveTrayIcon();
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = L"LiveHudWindowClass";
    RegisterClassExW(&wc);

    state.hwnd = CreateWindowExW(
        0,
        wc.lpszClassName,
        L"Live",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        1280,
        720,
        nullptr,
        nullptr,
        hInstance,
        &state);

    if (!state.hwnd) {
        CoUninitialize();
        return 1;
    }

    // Enable dark title bar when windowed on Windows 10/11
    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(state.hwnd, 20, &darkMode, sizeof(darkMode));

    state.SetFullscreen(!startWindowed);

    RECT client{};
    GetClientRect(state.hwnd, &client);
    state.width = std::max<UINT>(1, static_cast<UINT>(client.right - client.left));
    state.height = std::max<UINT>(1, static_cast<UINT>(client.bottom - client.top));

    if (!state.video.CreateSwapChain(state.hwnd, state.width, state.height, state.swapChain) ||
        !state.InitDirect2D()) {
        MessageBoxW(state.hwnd, L"Direct3D / Direct2D oluşturulamadı.", L"Live", MB_OK | MB_ICONERROR);
        DestroyWindow(state.hwnd);
        CoUninitialize();
        return 1;
    }

    ShowWindow(state.hwnd, SW_SHOW);
    UpdateWindow(state.hwnd);
    SetTimer(state.hwnd, kTimerRender, 16, nullptr);
    SetTimer(state.hwnd, kTimerCursor, kCursorHideMs, nullptr);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    state.d2dTarget.Reset();
    state.d2dContext.Reset();
    state.d2dDevice.Reset();
    state.swapChain.Reset();
    state.video.Shutdown();
    CoUninitialize();
    return 0;
}
