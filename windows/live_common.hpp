#pragma once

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
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfmediaengine.h>
#include <shellapi.h>

#include <atomic>
#include <string>
#include <vector>

namespace live {

// Minimal COM smart pointer compatible with both MinGW-w64 GCC and MSVC.
template <typename T>
class ComPtr {
public:
    ComPtr() : ptr_(nullptr) {}
    ComPtr(std::nullptr_t) : ptr_(nullptr) {}
    ComPtr(const ComPtr& other) : ptr_(other.ptr_) {
        if (ptr_) ptr_->AddRef();
    }
    ComPtr(ComPtr&& other) noexcept : ptr_(other.ptr_) {
        other.ptr_ = nullptr;
    }
    ~ComPtr() { Reset(); }

    ComPtr& operator=(const ComPtr& other) {
        if (this != &other) {
            Reset();
            ptr_ = other.ptr_;
            if (ptr_) ptr_->AddRef();
        }
        return *this;
    }
    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != &other) {
            Reset();
            ptr_ = other.ptr_;
            other.ptr_ = nullptr;
        }
        return *this;
    }
    ComPtr& operator=(std::nullptr_t) {
        Reset();
        return *this;
    }

    void Reset() {
        if (ptr_) {
            ptr_->Release();
            ptr_ = nullptr;
        }
    }

    T* Get() const { return ptr_; }
    T** GetAddressOf() { return &ptr_; }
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
    T* ptr_;
};

// Runtime helpers
void EnableDpiAwareness();
void AttachParentConsoleIfNeeded();
std::wstring Utf8ToWide(const std::string& utf8);
std::string WideToUtf8(const std::wstring& wide);
bool EqualsIgnoreCase(const std::wstring& a, const std::wstring& b);

// Path & profile resolution (matches scripts/assets.mjs and assets/profiles.json)
std::wstring GetExeDir();
std::wstring GetDefaultDataDir();
bool IsSupportedVideoPath(const std::wstring& path);
std::wstring ResolveVideoPath(const std::wstring& explicitPath = L"");
std::wstring FindInterFontPath();

// Desktop wallpaper parenting (Windows 11 24H2+ Raised Desktop + classic WorkerW)
struct DesktopAttachment {
    bool attached = false;
    bool raisedDesktop = false;
    HWND hostHandle = nullptr;
    std::string mode = "detached";
};

struct MonitorRect {
    RECT physical;
};

RECT GetVirtualDesktopRect();
std::vector<MonitorRect> EnumerateMonitors();
DesktopAttachment AttachWindowBehindDesktopIcons(HWND hwnd, const RECT& virtualBounds);
void RefreshSystemWallpaper();
bool ApplyDesktopWallpaper(const std::wstring& imagePath);
bool ApplyLockScreenImage(const std::wstring& imagePath, std::string* errorOut = nullptr);
HICON CreateLiveTrayIcon();

// GPU-accelerated video player using D3D11 + Media Foundation IMFMediaEngine
class VideoEngine {
public:
    VideoEngine();
    ~VideoEngine();

    bool Initialize(const std::wstring& videoPath, bool muted, std::wstring* errorOut = nullptr);
    void Shutdown();

    bool CreateSwapChain(HWND hwnd, UINT width, UINT height, ComPtr<IDXGISwapChain1>& swapChainOut);
    bool ResizeSwapChain(IDXGISwapChain1* swapChain, UINT width, UINT height);

    // Advances video stream clock; returns true if a new frame is ready.
    bool TickVideoFrame();
    // Blits the current video frame onto backBuffer covering destRect with aspect-fill center-crop.
    bool BlitCurrentFrame(ID3D11Texture2D* backBuffer, const RECT& destRect);
    bool HasVideoFrame() const;

    void Play();
    void Pause();
    bool IsPaused() const;
    void SetMuted(bool muted);
    bool IsMuted() const;
    bool GetNativeSize(UINT& width, UINT& height) const;

    ID3D11Device* Device() const { return d3dDevice_.Get(); }
    ID3D11DeviceContext* Context() const { return d3dContext_.Get(); }

    void NotifyEvent(DWORD event, DWORD_PTR param1, DWORD param2);

private:
    static MFVideoNormalizedRect ComputeAspectFillSourceRect(UINT videoW, UINT videoH, int destW, int destH);

    bool mfStarted_ = false;
    UINT resetToken_ = 0;
    ComPtr<ID3D11Device> d3dDevice_;
    ComPtr<ID3D11DeviceContext> d3dContext_;
    ComPtr<IDXGIFactory2> dxgiFactory_;
    ComPtr<IMFDXGIDeviceManager> dxgiManager_;
    ComPtr<IMFMediaEngine> mediaEngine_;
    std::atomic<bool> ready_{false};
    std::atomic<bool> failed_{false};
    std::atomic<bool> hasFrame_{false};
    bool userPaused_ = false;
    bool muted_ = true;
};

} // namespace live
