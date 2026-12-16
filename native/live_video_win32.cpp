// Windows native video host extension for GeaStack (@geastack/windows).
// Counterpart to native/live_video.mm on macOS: renders GPU-accelerated
// Media Foundation video (Resources/media/video.*) behind the TypeScript/JSX
// GeaStack HUD (src/index.tsx + src/styles.css).

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <d3d10.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfmediaengine.h>
#include <oleauto.h>

#include "gea_win32_host.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

constexpr COLORREF kChromaKey = RGB(1, 2, 3); // Matches package.json window.background "#010203"
constexpr wchar_t kVideoClassName[] = L"LiveGeaVideoSurface";
constexpr ULONGLONG kCursorHideMs = 1500;

template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { Reset(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    void Reset() {
        if (ptr_) {
            ptr_->Release();
            ptr_ = nullptr;
        }
    }
    T* Get() const { return ptr_; }
    T** ReleaseAndGetAddressOf() {
        Reset();
        return &ptr_;
    }
    T* operator->() const { return ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }

    template <typename U>
    HRESULT As(ComPtr<U>& out) const {
        if (!ptr_) return E_POINTER;
        return ptr_->QueryInterface(IID_PPV_ARGS(out.ReleaseAndGetAddressOf()));
    }

private:
    T* ptr_ = nullptr;
};

bool FileExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool IsSupportedVideo(const std::wstring& name) {
    size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    std::wstring ext = name.substr(dot);
    return _wcsicmp(ext.c_str(), L".mp4") == 0 ||
           _wcsicmp(ext.c_str(), L".mov") == 0 ||
           _wcsicmp(ext.c_str(), L".m4v") == 0;
}

std::wstring GetExeDir() {
    wchar_t buf[MAX_PATH * 4] = {};
    DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (len == 0 || len >= std::size(buf)) return L"";
    std::wstring path(buf, len);
    size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"" : path.substr(0, slash);
}

std::wstring FindVideoInDir(const std::wstring& dir) {
    if (dir.empty()) return L"";
    for (const wchar_t* ext : { L".mp4", L".mov", L".m4v" }) {
        std::wstring preferred = dir + L"\\video" + ext;
        if (FileExists(preferred)) return preferred;
    }
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return L"";
    std::vector<std::wstring> files;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::wstring n = fd.cFileName;
        if (IsSupportedVideo(n)) files.push_back(dir + L"\\" + n);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(files.begin(), files.end());
    return files.empty() ? L"" : files.front();
}

std::wstring FindBundledVideo() {
    DWORD envLen = GetEnvironmentVariableW(L"LIVE_VIDEO", nullptr, 0);
    if (envLen > 0) {
        std::wstring envPath(envLen, L'\0');
        DWORD got = GetEnvironmentVariableW(L"LIVE_VIDEO", &envPath[0], envLen);
        if (got > 0) {
            envPath.resize(got);
            if (FileExists(envPath) && IsSupportedVideo(envPath)) return envPath;
        }
    }

    std::wstring exeDir = GetExeDir();
    std::wstring bundled = FindVideoInDir(exeDir + L"\\Resources\\media");
    if (!bundled.empty()) return bundled;

    std::wstring adjacent = FindVideoInDir(exeDir + L"\\media");
    if (!adjacent.empty()) return adjacent;

    wchar_t cwd[MAX_PATH * 2] = {};
    if (GetCurrentDirectoryW(static_cast<DWORD>(std::size(cwd)), cwd) > 0) {
        std::wstring fromAssets = FindVideoInDir(std::wstring(cwd) + L"\\assets");
        if (!fromAssets.empty()) return fromAssets;
    }
    return L"";
}

struct LiveVideoExtensionState;

class EngineNotify final : public IMFMediaEngineNotify {
public:
    explicit EngineNotify(LiveVideoExtensionState* owner) : owner_(owner) {}

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFMediaEngineNotify)) {
            *ppv = static_cast<IMFMediaEngineNotify*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++ref_; }
    STDMETHODIMP_(ULONG) Release() override {
        ULONG c = --ref_;
        if (c == 0) delete this;
        return c;
    }
    STDMETHODIMP EventNotify(DWORD event, DWORD_PTR param1, DWORD param2) override;

private:
    std::atomic<ULONG> ref_{1};
    LiveVideoExtensionState* owner_;
};

struct LiveVideoExtensionState {
    HWND mainWindow = nullptr;
    HWND videoWindow = nullptr;
    bool mfStarted = false;
    bool isFullscreen = false;
    bool userPaused = false;
    bool cursorHidden = false;
    ULONGLONG lastMouseTick = 0;
    WINDOWPLACEMENT savedPlacement{ sizeof(WINDOWPLACEMENT) };
    UINT width = 1280;
    UINT height = 720;
    UINT resetToken = 0;

    ComPtr<ID3D11Device> d3dDevice;
    ComPtr<ID3D11DeviceContext> d3dContext;
    ComPtr<IDXGIFactory2> dxgiFactory;
    ComPtr<IDXGISwapChain1> swapChain;
    ComPtr<IMFDXGIDeviceManager> dxgiManager;
    ComPtr<IMFMediaEngine> mediaEngine;
    std::atomic<bool> hasFrame{false};

    void ApplyChromaKeyToGeaHost() {
        if (!mainWindow) return;
        EnumChildWindows(
            mainWindow,
            [](HWND child, LPARAM lParam) -> BOOL {
                auto* self = reinterpret_cast<LiveVideoExtensionState*>(lParam);
                if (child == self->videoWindow) return TRUE;
                wchar_t cls[64] = {};
                if (GetClassNameW(child, cls, static_cast<int>(std::size(cls))) > 0 &&
                    wcscmp(cls, L"GeaView") == 0) {
                    LONG_PTR ex = GetWindowLongPtrW(child, GWL_EXSTYLE);
                    if ((ex & WS_EX_LAYERED) == 0) {
                        SetWindowLongPtrW(child, GWL_EXSTYLE, ex | WS_EX_LAYERED);
                        SetLayeredWindowAttributes(child, kChromaKey, 255, LWA_COLORKEY);
                    }
                    if (self->videoWindow) {
                        SetWindowPos(self->videoWindow, HWND_BOTTOM, 0, 0, 0, 0,
                                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                    }
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(this));
    }

    void SetFullscreen(bool fullscreen) {
        if (!mainWindow) return;
        isFullscreen = fullscreen;
        LONG_PTR style = GetWindowLongPtrW(mainWindow, GWL_STYLE);
        if (fullscreen) {
            GetWindowPlacement(mainWindow, &savedPlacement);
            MONITORINFO mi{ sizeof(MONITORINFO) };
            GetMonitorInfoW(MonitorFromWindow(mainWindow, MONITOR_DEFAULTTOPRIMARY), &mi);
            SetWindowLongPtrW(mainWindow, GWL_STYLE, style & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW));
            SetWindowPos(
                mainWindow,
                HWND_TOP,
                mi.rcMonitor.left,
                mi.rcMonitor.top,
                mi.rcMonitor.right - mi.rcMonitor.left,
                mi.rcMonitor.bottom - mi.rcMonitor.top,
                SWP_NOOWNERZORDER | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        } else {
            SetWindowLongPtrW(mainWindow, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
            if (savedPlacement.rcNormalPosition.right > savedPlacement.rcNormalPosition.left) {
                SetWindowPlacement(mainWindow, &savedPlacement);
            } else {
                SetWindowPos(mainWindow, HWND_NOTOPMOST, 120, 80, 1280, 720, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
            }
            SetWindowPos(mainWindow, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
    }

    bool InitVideo(const std::wstring& videoPath) {
        if (FAILED(MFStartup(MF_VERSION))) return false;
        mfStarted = true;

        static const D3D_FEATURE_LEVEL kLevels[] = {
            D3D_FEATURE_LEVEL_11_1,
            D3D_FEATURE_LEVEL_11_0,
            D3D_FEATURE_LEVEL_10_1,
            D3D_FEATURE_LEVEL_10_0
        };

        HRESULT hr = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
            kLevels, static_cast<UINT>(std::size(kLevels)), D3D11_SDK_VERSION,
            d3dDevice.ReleaseAndGetAddressOf(), nullptr, d3dContext.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            hr = D3D11CreateDevice(
                nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
                D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                kLevels, static_cast<UINT>(std::size(kLevels)), D3D11_SDK_VERSION,
                d3dDevice.ReleaseAndGetAddressOf(), nullptr, d3dContext.ReleaseAndGetAddressOf());
        }
        if (FAILED(hr) || !d3dDevice) return false;

        ComPtr<ID3D10Multithread> mt;
        if (SUCCEEDED(d3dDevice.As(mt))) mt->SetMultithreadProtected(TRUE);

        ComPtr<IDXGIDevice> dxgiDevice;
        ComPtr<IDXGIAdapter> adapter;
        if (FAILED(d3dDevice.As(dxgiDevice)) ||
            FAILED(dxgiDevice->GetAdapter(adapter.ReleaseAndGetAddressOf())) ||
            FAILED(adapter->GetParent(IID_PPV_ARGS(dxgiFactory.ReleaseAndGetAddressOf())))) {
            return false;
        }

        if (FAILED(MFCreateDXGIDeviceManager(&resetToken, dxgiManager.ReleaseAndGetAddressOf())) ||
            FAILED(dxgiManager->ResetDevice(d3dDevice.Get(), resetToken))) {
            return false;
        }

        ComPtr<IMFMediaEngineClassFactory> factory;
        if (FAILED(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(factory.ReleaseAndGetAddressOf())))) {
            return false;
        }

        ComPtr<IMFAttributes> attrs;
        if (FAILED(MFCreateAttributes(attrs.ReleaseAndGetAddressOf(), 4))) return false;
        ComPtr<IMFMediaEngineNotify> notify;
        *notify.ReleaseAndGetAddressOf() = new EngineNotify(this);
        attrs->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, notify.Get());
        attrs->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, dxgiManager.Get());
        attrs->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);

        if (FAILED(factory->CreateInstance(0, attrs.Get(), mediaEngine.ReleaseAndGetAddressOf()))) {
            return false;
        }

        mediaEngine->SetLoop(TRUE);
        mediaEngine->SetMuted(TRUE);
        mediaEngine->SetVolume(1.0);
        mediaEngine->SetAutoPlay(TRUE);

        BSTR bstr = SysAllocString(videoPath.c_str());
        hr = mediaEngine->SetSource(bstr);
        SysFreeString(bstr);
        if (FAILED(hr)) return false;

        mediaEngine->Load();
        mediaEngine->Play();

        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = std::max<UINT>(1, width);
        desc.Height = std::max<UINT>(1, height);
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

        hr = dxgiFactory->CreateSwapChainForHwnd(d3dDevice.Get(), videoWindow, &desc, nullptr, nullptr, swapChain.ReleaseAndGetAddressOf());
        if (FAILED(hr)) {
            desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
            hr = dxgiFactory->CreateSwapChainForHwnd(d3dDevice.Get(), videoWindow, &desc, nullptr, nullptr, swapChain.ReleaseAndGetAddressOf());
        }
        return SUCCEEDED(hr);
    }

    void RenderFrame() {
        if (!mediaEngine || !swapChain) return;

        LONGLONG pts = 0;
        if (mediaEngine->OnVideoStreamTick(&pts) == S_OK) {
            hasFrame = true;
        }
        if (!hasFrame.load()) return;

        ComPtr<ID3D11Texture2D> backBuffer;
        if (FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.ReleaseAndGetAddressOf())))) return;

        DWORD vw = 0, vh = 0;
        mediaEngine->GetNativeVideoSize(&vw, &vh);

        MFVideoNormalizedRect src{ 0.0f, 0.0f, 1.0f, 1.0f };
        if (vw > 0 && vh > 0 && width > 0 && height > 0) {
            float va = static_cast<float>(vw) / static_cast<float>(vh);
            float da = static_cast<float>(width) / static_cast<float>(height);
            if (va > da) {
                float keep = da / va;
                src.left = (1.0f - keep) * 0.5f;
                src.right = 1.0f - src.left;
            } else if (da > va) {
                float keep = va / da;
                src.top = (1.0f - keep) * 0.5f;
                src.bottom = 1.0f - src.top;
            }
        }

        RECT dest{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
        MFARGB black{ 0, 0, 0, 255 };
        mediaEngine->TransferVideoFrame(backBuffer.Get(), &src, &dest, &black);
        swapChain->Present(0, 0);
    }

    void Shutdown() {
        if (cursorHidden) {
            ShowCursor(TRUE);
            cursorHidden = false;
        }
        if (mediaEngine) {
            mediaEngine->Shutdown();
            mediaEngine.Reset();
        }
        swapChain.Reset();
        dxgiManager.Reset();
        dxgiFactory.Reset();
        d3dContext.Reset();
        d3dDevice.Reset();
        if (videoWindow && IsWindow(videoWindow)) {
            DestroyWindow(videoWindow);
            videoWindow = nullptr;
        }
        if (mfStarted) {
            MFShutdown();
            mfStarted = false;
        }
    }
};

STDMETHODIMP EngineNotify::EventNotify(DWORD event, DWORD_PTR, DWORD) {
    if (owner_ && (event == MF_MEDIA_ENGINE_EVENT_CANPLAY || event == MF_MEDIA_ENGINE_EVENT_LOADEDDATA)) {
        if (!owner_->userPaused && owner_->mediaEngine) {
            owner_->mediaEngine->Play();
        }
    }
    return S_OK;
}

LiveVideoExtensionState gState;

LRESULT CALLBACK VideoSurfaceProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int extAttach(HWND window, RECT contentArea, double) {
    gState.mainWindow = window;
    gState.width = std::max<UINT>(1, static_cast<UINT>(contentArea.right - contentArea.left));
    gState.height = std::max<UINT>(1, static_cast<UINT>(contentArea.bottom - contentArea.top));
    gState.lastMouseTick = GetTickCount64();

    WNDCLASSEXW wc{ sizeof(WNDCLASSEXW) };
    wc.lpfnWndProc = VideoSurfaceProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = kVideoClassName;
    RegisterClassExW(&wc);

    gState.videoWindow = CreateWindowExW(
        WS_EX_TRANSPARENT,
        kVideoClassName,
        L"",
        WS_CHILD | WS_VISIBLE | WS_DISABLED,
        contentArea.left,
        contentArea.top,
        static_cast<int>(gState.width),
        static_cast<int>(gState.height),
        window,
        nullptr,
        wc.hInstance,
        nullptr);

    if (gState.videoWindow) {
        SetWindowPos(gState.videoWindow, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        std::wstring videoPath = FindBundledVideo();
        if (!videoPath.empty()) {
            gState.InitVideo(videoPath);
        } else {
            std::fprintf(stderr, "[live] No .mp4/.mov/.m4v asset found in Resources/media\n");
        }
    }

    if (!std::getenv("LIVE_WINDOWED")) {
        gState.SetFullscreen(true);
    }
    gState.ApplyChromaKeyToGeaHost();
    return 1;
}

void extLayout(RECT contentArea, double) {
    gState.width = std::max<UINT>(1, static_cast<UINT>(contentArea.right - contentArea.left));
    gState.height = std::max<UINT>(1, static_cast<UINT>(contentArea.bottom - contentArea.top));
    if (gState.videoWindow) {
        SetWindowPos(
            gState.videoWindow,
            HWND_BOTTOM,
            contentArea.left,
            contentArea.top,
            static_cast<int>(gState.width),
            static_cast<int>(gState.height),
            SWP_NOACTIVATE);
    }
    if (gState.swapChain) {
        if (gState.d3dContext) {
            gState.d3dContext->OMSetRenderTargets(0, nullptr, nullptr);
            gState.d3dContext->Flush();
        }
        gState.swapChain->ResizeBuffers(0, gState.width, gState.height, DXGI_FORMAT_UNKNOWN, 0);
    }
    gState.ApplyChromaKeyToGeaHost();
}

int extBeginFrame(void) {
    gState.ApplyChromaKeyToGeaHost();
    gState.RenderFrame();
    if (!gState.cursorHidden && (GetTickCount64() - gState.lastMouseTick) >= kCursorHideMs) {
        ShowCursor(FALSE);
        gState.cursorHidden = true;
    }
    return 1;
}

int extWindowMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM, LRESULT* result) {
    if (message == WM_KEYDOWN) {
        if (wParam == VK_ESCAPE || wParam == 'Q') {
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            *result = 0;
            return 1;
        }
        if (wParam == 'M' && gState.mediaEngine) {
            gState.mediaEngine->SetMuted(!gState.mediaEngine->GetMuted());
            *result = 0;
            return 1;
        }
        if (wParam == VK_SPACE && gState.mediaEngine) {
            if (gState.userPaused) {
                gState.userPaused = false;
                gState.mediaEngine->Play();
            } else {
                gState.userPaused = true;
                gState.mediaEngine->Pause();
            }
            *result = 0;
            return 1;
        }
        if (wParam == 'F') {
            gState.SetFullscreen(!gState.isFullscreen);
            *result = 0;
            return 1;
        }
    } else if (message == WM_MOUSEMOVE) {
        gState.lastMouseTick = GetTickCount64();
        if (gState.cursorHidden) {
            ShowCursor(TRUE);
            gState.cursorHidden = false;
        }
    }
    return 0;
}

void extDetach(void) {
    gState.Shutdown();
}

const gea_win32_host_extension kLiveVideoExtension = {
    GEA_WIN32_HOST_EXTENSION_VERSION,
    "live-video-win32",
    extAttach,
    extLayout,
    extBeginFrame,
    nullptr,
    extWindowMessage,
    extDetach,
};

struct LiveVideoWin32Registrar {
    LiveVideoWin32Registrar() {
        gea_win32_register_host_extension(&kLiveVideoExtension);
    }
};

static LiveVideoWin32Registrar gLiveVideoWin32Registrar;

} // namespace

#endif // _WIN32
