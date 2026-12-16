#include "live_common.hpp"

#include <wtsapi32.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr wchar_t kPipePath[] = L"\\\\.\\pipe\\LOCAL\\LiveWallpaper_IPC";
constexpr wchar_t kMutexName[] = L"Local\\LiveWallpaper_SingleInstance";

constexpr UINT kWmTrayIcon = WM_APP + 1;
constexpr UINT kWmIpcCommand = WM_APP + 2;
constexpr UINT_PTR kTimerRender = 1;
constexpr UINT_PTR kTimerReattach = 2;

constexpr UINT kCmdTogglePause = 1001;
constexpr UINT kCmdToggleMute = 1002;
constexpr UINT kCmdRefresh = 1003;
constexpr UINT kCmdOpenFolder = 1004;
constexpr UINT kCmdQuit = 1005;

struct IpcRequest {
    std::string command;
    std::string reply;
    HANDLE doneEvent = nullptr;
};

struct WallpaperDaemon {
    HWND hwnd = nullptr;
    UINT taskbarCreatedMsg = 0;
    NOTIFYICONDATAW nid{};
    HICON trayIcon = nullptr;

    std::wstring videoPath;
    live::VideoEngine video;
    live::ComPtr<IDXGISwapChain1> swapChain;
    live::DesktopAttachment attachment;
    RECT virtualBounds{};
    std::vector<live::MonitorRect> monitors;

    bool userPaused = false;
    bool systemPaused = false;
    std::atomic<bool> stopping{false};
    HANDLE stopEvent = nullptr;
    std::thread ipcThread;

    void AttachAndLayout() {
        if (!hwnd) return;
        virtualBounds = live::GetVirtualDesktopRect();
        monitors = live::EnumerateMonitors();
        attachment = live::AttachWindowBehindDesktopIcons(hwnd, virtualBounds);

        const int w = std::max<int>(1, virtualBounds.right - virtualBounds.left);
        const int h = std::max<int>(1, virtualBounds.bottom - virtualBounds.top);

        if (!attachment.attached) {
            LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            exStyle |= WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT;
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);
            SetWindowPos(
                hwnd,
                HWND_BOTTOM,
                virtualBounds.left,
                virtualBounds.top,
                w,
                h,
                SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }

        if (!swapChain) {
            video.CreateSwapChain(hwnd, static_cast<UINT>(w), static_cast<UINT>(h), swapChain);
        } else {
            video.ResizeSwapChain(swapChain.Get(), static_cast<UINT>(w), static_cast<UINT>(h));
        }
    }

    void RenderFrame() {
        if (!swapChain || userPaused || systemPaused) return;
        if (!video.TickVideoFrame() && video.HasVideoFrame()) {
            return;
        }

        live::ComPtr<ID3D11Texture2D> backBuffer;
        if (FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.ReleaseAndGetAddressOf())))) {
            return;
        }

        live::ComPtr<ID3D11RenderTargetView> rtv;
        if (SUCCEEDED(video.Device()->CreateRenderTargetView(backBuffer.Get(), nullptr, rtv.ReleaseAndGetAddressOf()))) {
            const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
            video.Context()->ClearRenderTargetView(rtv.Get(), black);
        }

        for (const live::MonitorRect& mon : monitors) {
            RECT rel{};
            rel.left = mon.physical.left - virtualBounds.left;
            rel.top = mon.physical.top - virtualBounds.top;
            rel.right = mon.physical.right - virtualBounds.left;
            rel.bottom = mon.physical.bottom - virtualBounds.top;
            video.BlitCurrentFrame(backBuffer.Get(), rel);
        }

        swapChain->Present(1, 0);
    }

    void SetUserPaused(bool paused) {
        userPaused = paused;
        if (userPaused) {
            video.Pause();
        } else if (!systemPaused) {
            video.Play();
        }
    }

    void SetSystemPaused(bool paused) {
        systemPaused = paused;
        if (systemPaused) {
            video.Pause();
        } else if (!userPaused) {
            video.Play();
        }
    }

    std::string StatusSummary() const {
        const char* stateStr = (userPaused || systemPaused) ? "paused" : "playing";
        const char* muteStr = video.IsMuted() ? "yes" : "no";
        return std::string("Live wallpaper is running (state=") + stateStr +
               ", muted=" + muteStr +
               ", mode=" + attachment.mode +
               ", video=" + live::WideToUtf8(videoPath) + ").";
    }

    std::string HandleCommandOnUiThread(const std::string& cmd) {
        if (cmd == "status") {
            return StatusSummary();
        }
        if (cmd == "play") {
            SetUserPaused(false);
            return "Playing.";
        }
        if (cmd == "pause") {
            SetUserPaused(true);
            return "Paused.";
        }
        if (cmd == "toggle-pause") {
            SetUserPaused(!userPaused);
            return userPaused ? "Paused." : "Playing.";
        }
        if (cmd == "toggle-mute") {
            video.SetMuted(!video.IsMuted());
            return video.IsMuted() ? "Muted." : "Unmuted.";
        }
        if (cmd == "refresh") {
            AttachAndLayout();
            return "Refreshed (" + attachment.mode + ").";
        }
        if (cmd == "stop") {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            return "Stopped Live wallpaper.";
        }
        return "Unknown command: " + cmd;
    }

    void ShowTrayMenu() {
        HMENU menu = CreatePopupMenu();
        if (!menu) return;

        AppendMenuW(menu, MF_STRING | MF_DISABLED | MF_GRAYED, 0, L"Live Wallpaper");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, kCmdTogglePause, userPaused ? L"Oynat" : L"Duraklat");
        AppendMenuW(menu, MF_STRING, kCmdToggleMute, video.IsMuted() ? L"Sesi Aç" : L"Sesi Kapat");
        AppendMenuW(menu, MF_STRING, kCmdRefresh, L"Duvar Kağıdını Yenile");
        AppendMenuW(menu, MF_STRING, kCmdOpenFolder, L"Klasörü Aç");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, kCmdQuit, L"Çıkış");

        POINT pt{};
        GetCursorPos(&pt);
        SetForegroundWindow(hwnd);
        TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, nullptr);
        PostMessageW(hwnd, WM_NULL, 0, 0);
        DestroyMenu(menu);
    }

    void StartIpcServer() {
        stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        ipcThread = std::thread([this]() {
            while (!stopping.load()) {
                HANDLE pipe = CreateNamedPipeW(
                    kPipePath,
                    PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                    PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
                    1,
                    1024,
                    1024,
                    0,
                    nullptr);

                if (pipe == INVALID_HANDLE_VALUE) {
                    Sleep(150);
                    continue;
                }

                OVERLAPPED ov{};
                ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                BOOL connected = ConnectNamedPipe(pipe, &ov);
                if (!connected) {
                    DWORD err = GetLastError();
                    if (err == ERROR_IO_PENDING) {
                        HANDLE waits[2] = { ov.hEvent, stopEvent };
                        DWORD res = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
                        if (res != WAIT_OBJECT_0 || stopping.load()) {
                            CancelIo(pipe);
                            CloseHandle(ov.hEvent);
                            CloseHandle(pipe);
                            break;
                        }
                        DWORD ignored = 0;
                        connected = GetOverlappedResult(pipe, &ov, &ignored, FALSE);
                    } else if (err == ERROR_PIPE_CONNECTED) {
                        connected = TRUE;
                    }
                }
                CloseHandle(ov.hEvent);

                if (connected && !stopping.load()) {
                    char buf[256] = {};
                    DWORD readBytes = 0;
                    OVERLAPPED rOv{};
                    rOv.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                    BOOL rOk = ReadFile(pipe, buf, sizeof(buf) - 1, &readBytes, &rOv);
                    if (!rOk && GetLastError() == ERROR_IO_PENDING) {
                        if (WaitForSingleObject(rOv.hEvent, 1500) == WAIT_OBJECT_0) {
                            GetOverlappedResult(pipe, &rOv, &readBytes, FALSE);
                        }
                    }
                    CloseHandle(rOv.hEvent);

                    std::string cmd(buf, readBytes);
                    while (!cmd.empty() && (cmd.back() == '\r' || cmd.back() == '\n' || cmd.back() == ' ')) {
                        cmd.pop_back();
                    }

                    IpcRequest req;
                    req.command = cmd;
                    req.doneEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                    if (PostMessageW(hwnd, kWmIpcCommand, 0, reinterpret_cast<LPARAM>(&req))) {
                        HANDLE waits[2] = { req.doneEvent, stopEvent };
                        WaitForMultipleObjects(2, waits, FALSE, 3000);
                    }
                    CloseHandle(req.doneEvent);

                    std::string reply = req.reply + "\r\n";
                    DWORD written = 0;
                    OVERLAPPED wOv{};
                    wOv.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                    BOOL wOk = WriteFile(pipe, reply.data(), static_cast<DWORD>(reply.size()), &written, &wOv);
                    if (!wOk && GetLastError() == ERROR_IO_PENDING) {
                        if (WaitForSingleObject(wOv.hEvent, 1500) == WAIT_OBJECT_0) {
                            GetOverlappedResult(pipe, &wOv, &written, FALSE);
                        }
                    }
                    CloseHandle(wOv.hEvent);
                    FlushFileBuffers(pipe);
                    DisconnectNamedPipe(pipe);
                }

                CloseHandle(pipe);
            }
        });
    }

    void StopIpcServer() {
        stopping = true;
        if (stopEvent) SetEvent(stopEvent);
        if (ipcThread.joinable()) ipcThread.join();
        if (stopEvent) {
            CloseHandle(stopEvent);
            stopEvent = nullptr;
        }
    }
};

LRESULT CALLBACK WallpaperWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* daemon = reinterpret_cast<WallpaperDaemon*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    if (daemon && daemon->taskbarCreatedMsg != 0 && msg == daemon->taskbarCreatedMsg) {
        // Re-register tray icon & re-attach behind icons after Explorer restarts
        Shell_NotifyIconW(NIM_ADD, &daemon->nid);
        SetTimer(hwnd, kTimerReattach, 800, nullptr);
        return 0;
    }

    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return 0;
    }
    case WM_TIMER:
        if (!daemon) return 0;
        if (wParam == kTimerRender) {
            daemon->RenderFrame();
        } else if (wParam == kTimerReattach) {
            KillTimer(hwnd, kTimerReattach);
            daemon->AttachAndLayout();
        }
        return 0;
    case WM_DISPLAYCHANGE:
        if (daemon) {
            SetTimer(hwnd, kTimerReattach, 250, nullptr);
        }
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (daemon) {
            if (wParam == WTS_SESSION_LOCK || wParam == WTS_CONSOLE_DISCONNECT || wParam == WTS_REMOTE_DISCONNECT) {
                daemon->SetSystemPaused(true);
            } else if (wParam == WTS_SESSION_UNLOCK || wParam == WTS_CONSOLE_CONNECT || wParam == WTS_REMOTE_CONNECT) {
                daemon->SetSystemPaused(false);
            }
        }
        return 0;
    case WM_POWERBROADCAST:
        if (daemon) {
            if (wParam == PBT_APMSUSPEND) {
                daemon->SetSystemPaused(true);
            } else if (wParam == PBT_APMRESUMESUSPEND || wParam == PBT_APMRESUMEAUTOMATIC) {
                daemon->SetSystemPaused(false);
                SetTimer(hwnd, kTimerReattach, 500, nullptr);
            }
        }
        return TRUE;
    case kWmTrayIcon:
        if (daemon) {
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                daemon->ShowTrayMenu();
            } else if (lParam == WM_LBUTTONDBLCLK) {
                daemon->SetUserPaused(!daemon->userPaused);
            }
        }
        return 0;
    case WM_COMMAND:
        if (daemon) {
            switch (LOWORD(wParam)) {
            case kCmdTogglePause:
                daemon->SetUserPaused(!daemon->userPaused);
                break;
            case kCmdToggleMute:
                daemon->video.SetMuted(!daemon->video.IsMuted());
                break;
            case kCmdRefresh:
                daemon->AttachAndLayout();
                break;
            case kCmdOpenFolder: {
                size_t pos = daemon->videoPath.find_last_of(L"\\/");
                std::wstring dir = (pos != std::wstring::npos) ? daemon->videoPath.substr(0, pos) : live::GetDefaultDataDir();
                ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                break;
            }
            case kCmdQuit:
                DestroyWindow(hwnd);
                break;
            }
        }
        return 0;
    case kWmIpcCommand:
        if (daemon && lParam) {
            auto* req = reinterpret_cast<IpcRequest*>(lParam);
            req->reply = daemon->HandleCommandOnUiThread(req->command);
            SetEvent(req->doneEvent);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        if (daemon) {
            KillTimer(hwnd, kTimerRender);
            KillTimer(hwnd, kTimerReattach);
            WTSUnRegisterSessionNotification(hwnd);
            Shell_NotifyIconW(NIM_DELETE, &daemon->nid);
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int SendIpcCommand(const std::string& command) {
    if (!WaitNamedPipeW(kPipePath, 1500)) {
        std::fprintf(stderr, "Live wallpaper is not running.\n");
        return 1;
    }

    HANDLE pipe = CreateFileW(
        kPipePath,
        GENERIC_READ | GENERIC_WRITE,
        0,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr);

    if (pipe == INVALID_HANDLE_VALUE) {
        std::fprintf(stderr, "Live wallpaper is not running.\n");
        return 1;
    }

    std::string payload = command + "\n";
    DWORD written = 0;
    WriteFile(pipe, payload.data(), static_cast<DWORD>(payload.size()), &written, nullptr);

    char buf[1024] = {};
    DWORD readBytes = 0;
    if (ReadFile(pipe, buf, sizeof(buf) - 1, &readBytes, nullptr) && readBytes > 0) {
        std::string reply(buf, readBytes);
        while (!reply.empty() && (reply.back() == '\r' || reply.back() == '\n')) {
            reply.pop_back();
        }
        if (!reply.empty()) {
            std::printf("%s\n", reply.c_str());
        }
    }

    CloseHandle(pipe);
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    live::EnableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::string command = "start";
    std::wstring explicitVideo;

    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if ((live::EqualsIgnoreCase(arg, L"--video") || live::EqualsIgnoreCase(arg, L"-v")) && i + 1 < argc) {
            explicitVideo = argv[++i];
        } else if (live::EqualsIgnoreCase(arg, L"--help") || live::EqualsIgnoreCase(arg, L"-h")) {
            live::AttachParentConsoleIfNeeded();
            std::printf("Usage: LiveWallpaper.exe [start|stop|play|pause|toggle-pause|toggle-mute|refresh|status] [--video <path>]\n");
            LocalFree(argv);
            CoUninitialize();
            return 0;
        } else if (!arg.empty() && arg[0] != L'-') {
            command = live::WideToUtf8(arg);
            for (char& c : command) {
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            }
        }
    }
    if (argv) LocalFree(argv);

    if (command == "stop" || command == "play" || command == "pause" ||
        command == "toggle-pause" || command == "toggle-mute" ||
        command == "refresh" || command == "status") {
        live::AttachParentConsoleIfNeeded();
        int code = SendIpcCommand(command);
        CoUninitialize();
        return code;
    }

    if (command != "start") {
        live::AttachParentConsoleIfNeeded();
        std::fprintf(stderr, "Usage: LiveWallpaper.exe [start|stop|play|pause|toggle-pause|toggle-mute|refresh|status] [--video <path>]\n");
        CoUninitialize();
        return 1;
    }

    HANDLE singleInstance = CreateMutexW(nullptr, TRUE, kMutexName);
    if (!singleInstance) {
        CoUninitialize();
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        SendIpcCommand("refresh");
        CloseHandle(singleInstance);
        CoUninitialize();
        return 0;
    }

    std::wstring videoPath = live::ResolveVideoPath(explicitVideo);
    if (videoPath.empty()) {
        MessageBoxW(
            nullptr,
            L"Live Wallpaper için video dosyası bulunamadı.\n\nassets\\video.mp4 ekleyin, LIVE_VIDEO ayarlayın veya\n%LOCALAPPDATA%\\Live\\video.mp4 konumuna bir video yerleştirin.",
            L"Live Wallpaper",
            MB_OK | MB_ICONWARNING);
        CloseHandle(singleInstance);
        CoUninitialize();
        return 1;
    }

    WallpaperDaemon daemon;
    daemon.videoPath = videoPath;
    daemon.taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");
    daemon.trayIcon = live::CreateLiveTrayIcon();

    std::wstring err;
    if (!daemon.video.Initialize(videoPath, true, &err)) {
        MessageBoxW(nullptr, err.c_str(), L"Live Wallpaper", MB_OK | MB_ICONERROR);
        DestroyIcon(daemon.trayIcon);
        CloseHandle(singleInstance);
        CoUninitialize();
        return 1;
    }

    WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
    wc.lpfnWndProc = WallpaperWndProc;
    wc.hInstance = hInstance;
    wc.hIcon = daemon.trayIcon;
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = L"LiveWallpaperHostClass";
    RegisterClassExW(&wc);

    daemon.hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        wc.lpszClassName,
        L"Live Wallpaper Host",
        WS_POPUP,
        -32000,
        -32000,
        320,
        180,
        nullptr,
        nullptr,
        hInstance,
        &daemon);

    if (!daemon.hwnd) {
        daemon.video.Shutdown();
        DestroyIcon(daemon.trayIcon);
        CloseHandle(singleInstance);
        CoUninitialize();
        return 1;
    }

    daemon.nid.cbSize = sizeof(NOTIFYICONDATAW);
    daemon.nid.hWnd = daemon.hwnd;
    daemon.nid.uID = 1;
    daemon.nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    daemon.nid.uCallbackMessage = kWmTrayIcon;
    daemon.nid.hIcon = daemon.trayIcon;
    wcsncpy_s(daemon.nid.szTip, L"Live Wallpaper", _TRUNCATE);
    Shell_NotifyIconW(NIM_ADD, &daemon.nid);

    WTSRegisterSessionNotification(daemon.hwnd, NOTIFY_FOR_THIS_SESSION);

    daemon.AttachAndLayout();
    daemon.StartIpcServer();
    SetTimer(daemon.hwnd, kTimerRender, 16, nullptr);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    daemon.StopIpcServer();
    daemon.swapChain.Reset();
    daemon.video.Shutdown();
    if (daemon.trayIcon) DestroyIcon(daemon.trayIcon);
    live::RefreshSystemWallpaper();

    CloseHandle(singleInstance);
    CoUninitialize();
    return 0;
}
