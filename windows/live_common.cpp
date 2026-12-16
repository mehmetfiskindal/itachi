#include "live_common.hpp"

#include <asyncinfo.h>
#include <d3d10.h>
#include <inspectable.h>
#include <oleauto.h>
#include <roapi.h>
#include <shlobj.h>
#include <winstring.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cwctype>
#include <fstream>
#include <sstream>
#include <thread>

namespace live {

namespace {

constexpr UINT kWmSpawnWorker = 0x052C;

bool FileExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring GetFullPath(const std::wstring& path) {
    if (path.empty()) return L"";
    DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (needed == 0) return path;
    std::wstring buf(needed, L'\0');
    DWORD written = GetFullPathNameW(path.c_str(), needed, &buf[0], nullptr);
    if (written == 0) return path;
    buf.resize(written);
    return buf;
}

std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    wchar_t last = a.back();
    if (last == L'\\' || last == L'/') return a + b;
    return a + L"\\" + b;
}

std::wstring ParentDir(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return L"";
    if (pos == 2 && path[1] == L':') return path.substr(0, 3);
    return path.substr(0, pos);
}

std::wstring GetEnvVar(const wchar_t* name) {
    DWORD len = GetEnvironmentVariableW(name, nullptr, 0);
    if (len == 0) return L"";
    std::wstring val(len, L'\0');
    DWORD got = GetEnvironmentVariableW(name, &val[0], len);
    if (got == 0) return L"";
    val.resize(got);
    return val;
}

std::wstring FindVideoInDirectory(const std::wstring& dir) {
    if (dir.empty() || !DirExists(dir)) return L"";

    static const wchar_t* kExts[] = { L".mp4", L".mov", L".m4v" };
    for (const wchar_t* ext : kExts) {
        std::wstring preferred = JoinPath(dir, std::wstring(L"video") + ext);
        if (FileExists(preferred)) return GetFullPath(preferred);
    }

    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(JoinPath(dir, L"*").c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return L"";

    std::vector<std::wstring> matches;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::wstring name = fd.cFileName;
        if (IsSupportedVideoPath(name)) {
            matches.push_back(JoinPath(dir, name));
        }
    } while (FindNextFileW(hFind, &fd));
    FindClose(hFind);

    std::sort(matches.begin(), matches.end(), [](const std::wstring& a, const std::wstring& b) {
        return _wcsicmp(a.c_str(), b.c_str()) < 0;
    });
    return matches.empty() ? L"" : GetFullPath(matches.front());
}

std::wstring FindRepoRoot() {
    wchar_t cwdBuf[MAX_PATH] = {};
    std::wstring cwd;
    DWORD cwdLen = GetCurrentDirectoryW(MAX_PATH, cwdBuf);
    if (cwdLen > 0 && cwdLen < MAX_PATH) {
        cwd = cwdBuf;
    }

    std::wstring starts[2] = { cwd, GetExeDir() };
    for (const std::wstring& start : starts) {
        std::wstring cur = start;
        for (int depth = 0; depth < 6 && !cur.empty(); ++depth) {
            if (FileExists(JoinPath(cur, L"assets\\profiles.json")) &&
                FileExists(JoinPath(cur, L"package.json"))) {
                return cur;
            }
            std::wstring parent = ParentDir(cur);
            if (parent == cur) break;
            cur = parent;
        }
    }
    return L"";
}

// Extracts "sources": [ "a.mp4", ... ] from the given profile block in assets/profiles.json.
std::vector<std::string> ParseProfileSources(const std::string& json, const std::string& profileName) {
    std::vector<std::string> result;
    std::string needle = "\"" + profileName + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return result;

    size_t braceStart = json.find('{', pos + needle.size());
    if (braceStart == std::string::npos) return result;

    int depth = 0;
    size_t braceEnd = braceStart;
    bool inString = false;
    bool escape = false;
    for (size_t i = braceStart; i < json.size(); ++i) {
        char c = json[i];
        if (inString) {
            if (escape) {
                escape = false;
            } else if (c == '\\') {
                escape = true;
            } else if (c == '"') {
                inString = false;
            }
            continue;
        }
        if (c == '"') {
            inString = true;
        } else if (c == '{') {
            ++depth;
        } else if (c == '}') {
            --depth;
            if (depth == 0) {
                braceEnd = i;
                break;
            }
        }
    }
    if (braceEnd <= braceStart) return result;

    std::string block = json.substr(braceStart, braceEnd - braceStart + 1);
    size_t srcKey = block.find("\"sources\"");
    if (srcKey == std::string::npos) return result;
    size_t arrStart = block.find('[', srcKey);
    size_t arrEnd = block.find(']', arrStart);
    if (arrStart == std::string::npos || arrEnd == std::string::npos) return result;

    std::string arr = block.substr(arrStart + 1, arrEnd - arrStart - 1);
    size_t i = 0;
    while (i < arr.size()) {
        size_t q1 = arr.find('"', i);
        if (q1 == std::string::npos) break;
        std::string item;
        bool esc = false;
        size_t j = q1 + 1;
        for (; j < arr.size(); ++j) {
            char c = arr[j];
            if (esc) {
                item.push_back(c);
                esc = false;
            } else if (c == '\\') {
                esc = true;
            } else if (c == '"') {
                break;
            } else {
                item.push_back(c);
            }
        }
        if (!item.empty()) result.push_back(item);
        i = j + 1;
    }
    return result;
}

std::wstring ResolveFromProfiles(const std::wstring& repoRoot) {
    std::wstring profilesPath = JoinPath(repoRoot, L"assets\\profiles.json");
    std::ifstream file(WideToUtf8(profilesPath), std::ios::binary);
    if (!file) return L"";

    std::ostringstream ss;
    ss << file.rdbuf();
    std::string json = ss.str();

    std::wstring profileW = GetEnvVar(L"LIVE_PROFILE");
    std::string profile = profileW.empty() ? "desktop" : WideToUtf8(profileW);

    std::vector<std::string> sources = ParseProfileSources(json, profile);
    std::wstring assetsDir = JoinPath(repoRoot, L"assets");
    for (const std::string& rel : sources) {
        std::wstring candidate = JoinPath(assetsDir, Utf8ToWide(rel));
        if (FileExists(candidate) && IsSupportedVideoPath(candidate)) {
            return GetFullPath(candidate);
        }
    }
    return L"";
}

class MediaEngineNotify final : public IMFMediaEngineNotify {
public:
    explicit MediaEngineNotify(VideoEngine* owner) : owner_(owner) {}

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

    STDMETHODIMP_(ULONG) AddRef() override {
        return ++refCount_;
    }

    STDMETHODIMP_(ULONG) Release() override {
        ULONG c = --refCount_;
        if (c == 0) delete this;
        return c;
    }

    STDMETHODIMP EventNotify(DWORD event, DWORD_PTR param1, DWORD param2) override {
        if (owner_) {
            owner_->NotifyEvent(event, param1, param2);
        }
        return S_OK;
    }

private:
    std::atomic<ULONG> refCount_{1};
    VideoEngine* owner_;
};

} // namespace

void EnableDpiAwareness() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
        auto fn = reinterpret_cast<SetDpiCtxFn>(
            reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDpiAwarenessContext")));
        if (fn && fn(reinterpret_cast<HANDLE>(static_cast<intptr_t>(-4)))) {
            return;
        }
    }
    SetProcessDPIAware();
}

void AttachParentConsoleIfNeeded() {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (hOut != INVALID_HANDLE_VALUE && hOut != nullptr) {
        if (GetFileType(hOut) == FILE_TYPE_PIPE || GetFileType(hOut) == FILE_TYPE_DISK || GetConsoleMode(hOut, &mode)) {
            return;
        }
    }
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* dummy = nullptr;
        freopen_s(&dummy, "CONOUT$", "w", stdout);
        freopen_s(&dummy, "CONOUT$", "w", stderr);
    }
}

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return L"";
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return L"";
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), &out[0], needed);
    return out;
}

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return "";
    int needed = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return "";
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), &out[0], needed, nullptr, nullptr);
    return out;
}

bool EqualsIgnoreCase(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

std::wstring GetExeDir() {
    wchar_t buf[MAX_PATH * 4] = {};
    DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (len == 0 || len >= std::size(buf)) return L"";
    return ParentDir(std::wstring(buf, len));
}

std::wstring GetDefaultDataDir() {
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path)) && path) {
        std::wstring result = JoinPath(path, L"Live");
        CoTaskMemFree(path);
        return result;
    }
    std::wstring env = GetEnvVar(L"LOCALAPPDATA");
    return env.empty() ? GetExeDir() : JoinPath(env, L"Live");
}

bool IsSupportedVideoPath(const std::wstring& path) {
    size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    std::wstring ext = path.substr(dot);
    return EqualsIgnoreCase(ext, L".mp4") ||
           EqualsIgnoreCase(ext, L".mov") ||
           EqualsIgnoreCase(ext, L".m4v");
}

std::wstring ResolveVideoPath(const std::wstring& explicitPath) {
    if (!explicitPath.empty()) {
        std::wstring full = GetFullPath(explicitPath);
        if (FileExists(full) && IsSupportedVideoPath(full)) return full;
        return L"";
    }

    std::wstring envVideo = GetEnvVar(L"LIVE_VIDEO");
    if (!envVideo.empty()) {
        std::wstring full = GetFullPath(envVideo);
        if (FileExists(full) && IsSupportedVideoPath(full)) return full;
        return L"";
    }

    std::wstring envData = GetEnvVar(L"LIVE_DATA_DIR");
    if (!envData.empty()) {
        std::wstring found = FindVideoInDirectory(envData);
        if (!found.empty()) return found;
    }

    std::wstring exeDir = GetExeDir();
    std::wstring fromExeMedia = FindVideoInDirectory(JoinPath(exeDir, L"media"));
    if (!fromExeMedia.empty()) return fromExeMedia;

    std::wstring fromExeDir = FindVideoInDirectory(exeDir);
    if (!fromExeDir.empty()) return fromExeDir;

    std::wstring repoRoot = FindRepoRoot();
    if (!repoRoot.empty()) {
        std::wstring fromProfiles = ResolveFromProfiles(repoRoot);
        if (!fromProfiles.empty()) return fromProfiles;

        std::wstring fromAssets = FindVideoInDirectory(JoinPath(repoRoot, L"assets"));
        if (!fromAssets.empty()) return fromAssets;
    }

    return FindVideoInDirectory(GetDefaultDataDir());
}

std::wstring FindInterFontPath() {
    std::wstring exeDir = GetExeDir();
    std::wstring dataDir = GetDefaultDataDir();
    std::vector<std::wstring> candidates = {
        JoinPath(exeDir, L"Inter-Regular.ttf"),
        JoinPath(exeDir, L"fonts\\Inter-Regular.ttf"),
        JoinPath(dataDir, L"Inter-Regular.ttf"),
        JoinPath(dataDir, L"fonts\\Inter-Regular.ttf"),
    };

    std::wstring repoRoot = FindRepoRoot();
    if (!repoRoot.empty()) {
        candidates.push_back(JoinPath(repoRoot, L"assets\\fonts\\Inter-Regular.ttf"));
    }

    for (const std::wstring& path : candidates) {
        if (FileExists(path)) return GetFullPath(path);
    }
    return L"";
}

RECT GetVirtualDesktopRect() {
    RECT r{};
    r.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    r.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (w <= 0 || h <= 0) {
        w = GetSystemMetrics(SM_CXSCREEN);
        h = GetSystemMetrics(SM_CYSCREEN);
        r.left = 0;
        r.top = 0;
    }
    r.right = r.left + w;
    r.bottom = r.top + h;
    return r;
}

std::vector<MonitorRect> EnumerateMonitors() {
    std::vector<MonitorRect> monitors;
    EnumDisplayMonitors(
        nullptr,
        nullptr,
        [](HMONITOR, HDC, LPRECT lprcMonitor, LPARAM dwData) -> BOOL {
            auto* list = reinterpret_cast<std::vector<MonitorRect>*>(dwData);
            if (lprcMonitor) {
                list->push_back(MonitorRect{ *lprcMonitor });
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&monitors));

    if (monitors.empty()) {
        monitors.push_back(MonitorRect{ GetVirtualDesktopRect() });
    }
    return monitors;
}

DesktopAttachment AttachWindowBehindDesktopIcons(HWND hwnd, const RECT& virtualBounds) {
    DesktopAttachment result;
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman) return result;

    DWORD_PTR msgResult = 0;
    SendMessageTimeoutW(progman, kWmSpawnWorker, 0xD, 0x1, SMTO_NORMAL, 1000, &msgResult);

    HWND progmanDefView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
    HWND progmanWorker = FindWindowExW(progman, nullptr, L"WorkerW", nullptr);
    LONG_PTR progmanEx = GetWindowLongPtrW(progman, GWL_EXSTYLE);
    bool hasNoRedir = (progmanEx & WS_EX_NOREDIRECTIONBITMAP) != 0;

    const int width = virtualBounds.right - virtualBounds.left;
    const int height = virtualBounds.bottom - virtualBounds.top;

    // Windows 11 24H2+ Raised Desktop mode
    if (progmanDefView && (progmanWorker || hasNoRedir)) {
        LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        style &= ~(static_cast<LONG_PTR>(WS_POPUP | WS_CAPTION | WS_THICKFRAME));
        style |= WS_CHILD | WS_VISIBLE;
        SetWindowLongPtrW(hwnd, GWL_STYLE, style);

        LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        exStyle |= WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT;
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);
        SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);

        SetParent(hwnd, progman);

        POINT pt{ virtualBounds.left, virtualBounds.top };
        ScreenToClient(progman, &pt);

        SetWindowPos(
            hwnd,
            progmanDefView,
            pt.x,
            pt.y,
            width,
            height,
            SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);

        if (progmanWorker) {
            SetWindowPos(
                progmanWorker,
                hwnd,
                0,
                0,
                0,
                0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }

        result.attached = true;
        result.raisedDesktop = true;
        result.hostHandle = progman;
        result.mode = "win11-24h2-raised-desktop";
        return result;
    }

    // Classic Windows 10 / Windows 11 (<24H2) WorkerW mode
    auto findWorkerW = []() -> HWND {
        HWND found = nullptr;
        EnumWindows(
            [](HWND top, LPARAM lParam) -> BOOL {
                HWND defView = FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr);
                if (defView) {
                    *reinterpret_cast<HWND*>(lParam) = FindWindowExW(nullptr, top, L"WorkerW", nullptr);
                    return FALSE;
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&found));
        return found;
    };

    HWND workerW = findWorkerW();
    if (!workerW) {
        SendMessageTimeoutW(progman, kWmSpawnWorker, 0, 0, SMTO_NORMAL, 1000, &msgResult);
        workerW = findWorkerW();
    }

    if (workerW) {
        LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        style &= ~(static_cast<LONG_PTR>(WS_POPUP | WS_CAPTION | WS_THICKFRAME));
        style |= WS_CHILD | WS_VISIBLE;
        SetWindowLongPtrW(hwnd, GWL_STYLE, style);

        LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        exStyle |= WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT;
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, exStyle);

        SetParent(hwnd, workerW);

        POINT pt{ virtualBounds.left, virtualBounds.top };
        ScreenToClient(workerW, &pt);

        SetWindowPos(
            hwnd,
            HWND_TOP,
            pt.x,
            pt.y,
            width,
            height,
            SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);

        result.attached = true;
        result.raisedDesktop = false;
        result.hostHandle = workerW;
        result.mode = "classic-workerw";
        return result;
    }

    return result;
}

void RefreshSystemWallpaper() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        wchar_t buf[MAX_PATH * 4] = {};
        DWORD size = sizeof(buf);
        DWORD type = 0;
        if (RegQueryValueExW(key, L"WallPaper", nullptr, &type, reinterpret_cast<BYTE*>(buf), &size) == ERROR_SUCCESS &&
            (type == REG_SZ || type == REG_EXPAND_SZ) && buf[0] != L'\0') {
            SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, buf, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
        }
        RegCloseKey(key);
    }
}

bool ApplyDesktopWallpaper(const std::wstring& imagePath) {
    std::wstring full = GetFullPath(imagePath);
    if (!FileExists(full)) return false;

    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
        const wchar_t* style = L"10"; // Fill (aspect-fill)
        const wchar_t* tile = L"0";
        RegSetValueExW(key, L"WallpaperStyle", 0, REG_SZ, reinterpret_cast<const BYTE*>(style), static_cast<DWORD>((wcslen(style) + 1) * sizeof(wchar_t)));
        RegSetValueExW(key, L"TileWallpaper", 0, REG_SZ, reinterpret_cast<const BYTE*>(tile), static_cast<DWORD>((wcslen(tile) + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
    }

    return SystemParametersInfoW(
               SPI_SETDESKWALLPAPER,
               0,
               const_cast<wchar_t*>(full.c_str()),
               SPIF_UPDATEINIFILE | SPIF_SENDCHANGE) != FALSE;
}

namespace {

// Exact WinRT ABI IIDs verified against Windows 11 WinMetadata:
// IAsyncInfo:          {00000036-0000-0000-C000-000000000046}
// IStorageFileStatics: {5984C710-DAF2-43C8-8BB4-A4D3EACFD03F}
// ILockScreenStatics:  {3EE9D3AD-B607-40AE-B426-7631D9821269}
constexpr GUID kIidIAsyncInfo =
    { 0x00000036, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
constexpr GUID kIidIStorageFileStatics =
    { 0x5984C710, 0xDAF2, 0x43C8, { 0x8B, 0xB4, 0xA4, 0xD3, 0xEA, 0xCF, 0xD0, 0x3F } };
constexpr GUID kIidILockScreenStatics =
    { 0x3EE9D3AD, 0xB607, 0x40AE, { 0xB4, 0x26, 0x76, 0x31, 0xD9, 0x82, 0x12, 0x69 } };

struct IAsyncOperationStorageFileAbi : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE put_Completed(IUnknown* handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(IUnknown** handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults(IInspectable** results) = 0;
};

struct IAsyncActionAbi : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE put_Completed(IUnknown* handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(IUnknown** handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults() = 0;
};

struct IStorageFileStaticsAbi : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetFileFromPathAsync(
        HSTRING path,
        IAsyncOperationStorageFileAbi** operation) = 0;
};

struct ILockScreenStaticsAbi : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_OriginalImageFile(IInspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetImageStream(IInspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetImageFileAsync(
        IInspectable* value,
        IAsyncActionAbi** action) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetImageStreamAsync(
        IInspectable* value,
        IAsyncActionAbi** action) = 0;
};

struct HStringGuard {
    HSTRING value = nullptr;
    explicit HStringGuard(const wchar_t* text) {
        if (text) {
            WindowsCreateString(text, static_cast<UINT32>(wcslen(text)), &value);
        }
    }
    ~HStringGuard() {
        if (value) WindowsDeleteString(value);
    }
};

bool WaitAsyncInfo(IUnknown* asyncObj, HRESULT& errorCodeOut) {
    errorCodeOut = S_OK;
    if (!asyncObj) return false;
    ComPtr<IAsyncInfo> info;
    if (FAILED(asyncObj->QueryInterface(kIidIAsyncInfo, reinterpret_cast<void**>(info.ReleaseAndGetAddressOf())))) {
        return false;
    }
    AsyncStatus status = AsyncStatus::Started;
    for (int i = 0; i < 500; ++i) {
        if (FAILED(info->get_Status(&status))) return false;
        if (status != AsyncStatus::Started) break;
        Sleep(20);
    }
    info->get_ErrorCode(&errorCodeOut);
    return status == AsyncStatus::Completed && SUCCEEDED(errorCodeOut);
}

bool ApplyLockScreenImageOnMtaThread(const std::wstring& fullPath, std::string& errorOut) {
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    bool didRoInit = SUCCEEDED(hr);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) {
        errorOut = "RoInitialize failed.";
        return false;
    }

    bool ok = false;
    {
        HStringGuard storageClass(L"Windows.Storage.StorageFile");
        ComPtr<IStorageFileStaticsAbi> fileStatics;
        hr = RoGetActivationFactory(
            storageClass.value,
            kIidIStorageFileStatics,
            reinterpret_cast<void**>(fileStatics.ReleaseAndGetAddressOf()));

        if (FAILED(hr) || !fileStatics) {
            errorOut = "Failed to get StorageFile activation factory.";
        } else {
            HStringGuard filePathStr(fullPath.c_str());
            ComPtr<IAsyncOperationStorageFileAbi> fileOp;
            hr = fileStatics->GetFileFromPathAsync(filePathStr.value, fileOp.ReleaseAndGetAddressOf());
            HRESULT asyncErr = S_OK;
            if (FAILED(hr) || !fileOp || !WaitAsyncInfo(fileOp.Get(), asyncErr)) {
                char buf[128];
                std::snprintf(buf, sizeof(buf), "StorageFile.GetFileFromPathAsync failed (0x%08lX / 0x%08lX).",
                              static_cast<unsigned long>(hr), static_cast<unsigned long>(asyncErr));
                errorOut = buf;
            } else {
                ComPtr<IInspectable> storageFile;
                hr = fileOp->GetResults(storageFile.ReleaseAndGetAddressOf());
                if (FAILED(hr) || !storageFile) {
                    errorOut = "StorageFile.GetResults failed.";
                } else {
                    HStringGuard lockClass(L"Windows.System.UserProfile.LockScreen");
                    ComPtr<ILockScreenStaticsAbi> lockStatics;
                    hr = RoGetActivationFactory(
                        lockClass.value,
                        kIidILockScreenStatics,
                        reinterpret_cast<void**>(lockStatics.ReleaseAndGetAddressOf()));
                    if (FAILED(hr) || !lockStatics) {
                        errorOut = "Failed to get LockScreen activation factory.";
                    } else {
                        ComPtr<IAsyncActionAbi> action;
                        hr = lockStatics->SetImageFileAsync(storageFile.Get(), action.ReleaseAndGetAddressOf());
                        HRESULT lockErr = S_OK;
                        if (FAILED(hr) || !action || !WaitAsyncInfo(action.Get(), lockErr)) {
                            char buf[128];
                            std::snprintf(buf, sizeof(buf), "LockScreen.SetImageFileAsync failed (0x%08lX / 0x%08lX).",
                                          static_cast<unsigned long>(hr), static_cast<unsigned long>(lockErr));
                            errorOut = buf;
                        } else {
                            hr = action->GetResults();
                            ok = SUCCEEDED(hr);
                            if (!ok) {
                                errorOut = "LockScreen.SetImageFileAsync returned error.";
                            }
                        }
                    }
                }
            }
        }
    }

    if (didRoInit) {
        RoUninitialize();
    }
    return ok;
}

} // namespace

bool ApplyLockScreenImage(const std::wstring& imagePath, std::string* errorOut) {
    std::wstring full = GetFullPath(imagePath);
    if (!FileExists(full)) {
        if (errorOut) *errorOut = "Lock screen image file not found.";
        return false;
    }

    bool ok = false;
    std::string err;
    std::thread worker([&]() {
        ok = ApplyLockScreenImageOnMtaThread(full, err);
    });
    worker.join();
    if (!ok && errorOut) {
        *errorOut = err;
    }
    return ok;
}

HICON CreateLiveTrayIcon() {
    constexpr int kSize = 32;
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = kSize;
    bi.bV5Height = -kSize;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP colorBmp = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, hdc);
    if (!colorBmp || !bits) return LoadIconW(nullptr, IDI_APPLICATION);

    auto* pixels = static_cast<uint32_t*>(bits);
    const float cx = (kSize - 1) * 0.5f;
    const float cy = (kSize - 1) * 0.5f;

    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            float dx = x - cx;
            float dy = y - cy;
            float d = std::sqrt(dx * dx + dy * dy);
            uint32_t argb = 0x00000000;
            if (d <= 6.2f) {
                argb = 0xFFEF4444; // bright red center dot
            } else if (d >= 12.0f && d <= 14.8f) {
                argb = 0xDCEFEF44; // placeholder replaced below
                argb = 0xDCEF4444; // red ring
            } else if (d < 12.0f) {
                argb = 0xF00E0A0E; // dark interior
            }
            pixels[y * kSize + x] = argb;
        }
    }

    HBITMAP maskBmp = CreateBitmap(kSize, kSize, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmMask = maskBmp;
    ii.hbmColor = colorBmp;
    HICON icon = CreateIconIndirect(&ii);

    DeleteObject(colorBmp);
    DeleteObject(maskBmp);
    return icon ? icon : LoadIconW(nullptr, IDI_APPLICATION);
}

VideoEngine::VideoEngine() = default;

VideoEngine::~VideoEngine() {
    Shutdown();
}

bool VideoEngine::Initialize(const std::wstring& videoPath, bool muted, std::wstring* errorOut) {
    Shutdown();
    muted_ = muted;

    HRESULT hr = MFStartup(MF_VERSION);
    if (FAILED(hr)) {
        if (errorOut) *errorOut = L"Media Foundation başlatılamadı.";
        return false;
    }
    mfStarted_ = true;

    static const D3D_FEATURE_LEVEL kLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0
    };

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    hr = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        flags,
        kLevels,
        static_cast<UINT>(std::size(kLevels)),
        D3D11_SDK_VERSION,
        d3dDevice_.ReleaseAndGetAddressOf(),
        nullptr,
        d3dContext_.ReleaseAndGetAddressOf());

    if (FAILED(hr)) {
        hr = D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            kLevels,
            static_cast<UINT>(std::size(kLevels)),
            D3D11_SDK_VERSION,
            d3dDevice_.ReleaseAndGetAddressOf(),
            nullptr,
            d3dContext_.ReleaseAndGetAddressOf());
    }

    if (FAILED(hr)) {
        hr = D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_WARP,
            nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            kLevels,
            static_cast<UINT>(std::size(kLevels)),
            D3D11_SDK_VERSION,
            d3dDevice_.ReleaseAndGetAddressOf(),
            nullptr,
            d3dContext_.ReleaseAndGetAddressOf());
    }

    if (FAILED(hr) || !d3dDevice_) {
        if (errorOut) *errorOut = L"Direct3D 11 cihazı oluşturulamadı.";
        Shutdown();
        return false;
    }

    ComPtr<ID3D10Multithread> multithread;
    if (SUCCEEDED(d3dDevice_.As(multithread))) {
        multithread->SetMultithreadProtected(TRUE);
    }

    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<IDXGIAdapter> adapter;
    if (FAILED(d3dDevice_.As(dxgiDevice)) ||
        FAILED(dxgiDevice->GetAdapter(adapter.ReleaseAndGetAddressOf())) ||
        FAILED(adapter->GetParent(IID_PPV_ARGS(dxgiFactory_.ReleaseAndGetAddressOf())))) {
        if (errorOut) *errorOut = L"DXGI Factory alınamadı.";
        Shutdown();
        return false;
    }

    hr = MFCreateDXGIDeviceManager(&resetToken_, dxgiManager_.ReleaseAndGetAddressOf());
    if (SUCCEEDED(hr)) {
        hr = dxgiManager_->ResetDevice(d3dDevice_.Get(), resetToken_);
    }
    if (FAILED(hr)) {
        if (errorOut) *errorOut = L"DXGI Device Manager oluşturulamadı.";
        Shutdown();
        return false;
    }

    ComPtr<IMFMediaEngineClassFactory> factory;
    hr = CoCreateInstance(
        CLSID_MFMediaEngineClassFactory,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(factory.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) {
        if (errorOut) *errorOut = L"Media Foundation MediaEngine fabrikası oluşturulamadı.";
        Shutdown();
        return false;
    }

    ComPtr<IMFAttributes> attrs;
    hr = MFCreateAttributes(attrs.ReleaseAndGetAddressOf(), 4);
    if (FAILED(hr)) {
        Shutdown();
        return false;
    }

    ComPtr<IMFMediaEngineNotify> notify;
    *notify.ReleaseAndGetAddressOf() = new MediaEngineNotify(this);
    attrs->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, notify.Get());
    attrs->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, dxgiManager_.Get());
    attrs->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);

    hr = factory->CreateInstance(0, attrs.Get(), mediaEngine_.ReleaseAndGetAddressOf());
    if (FAILED(hr) || !mediaEngine_) {
        if (errorOut) *errorOut = L"IMFMediaEngine başlatılamadı.";
        Shutdown();
        return false;
    }

    mediaEngine_->SetLoop(TRUE);
    mediaEngine_->SetMuted(muted_ ? TRUE : FALSE);
    mediaEngine_->SetVolume(1.0);
    mediaEngine_->SetAutoPlay(TRUE);

    BSTR bstrPath = SysAllocString(videoPath.c_str());
    hr = mediaEngine_->SetSource(bstrPath);
    SysFreeString(bstrPath);

    if (FAILED(hr)) {
        if (errorOut) *errorOut = L"Video kaynağı açılamadı: " + videoPath;
        Shutdown();
        return false;
    }

    mediaEngine_->Load();
    mediaEngine_->Play();
    return true;
}

void VideoEngine::Shutdown() {
    if (mediaEngine_) {
        mediaEngine_->Shutdown();
        mediaEngine_.Reset();
    }
    dxgiManager_.Reset();
    dxgiFactory_.Reset();
    d3dContext_.Reset();
    d3dDevice_.Reset();
    if (mfStarted_) {
        MFShutdown();
        mfStarted_ = false;
    }
    ready_ = false;
    failed_ = false;
    hasFrame_ = false;
}

bool VideoEngine::CreateSwapChain(HWND hwnd, UINT width, UINT height, ComPtr<IDXGISwapChain1>& swapChainOut) {
    if (!dxgiFactory_ || !d3dDevice_ || !hwnd) return false;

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

    HRESULT hr = dxgiFactory_->CreateSwapChainForHwnd(
        d3dDevice_.Get(),
        hwnd,
        &desc,
        nullptr,
        nullptr,
        swapChainOut.ReleaseAndGetAddressOf());

    if (FAILED(hr)) {
        desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        hr = dxgiFactory_->CreateSwapChainForHwnd(
            d3dDevice_.Get(),
            hwnd,
            &desc,
            nullptr,
            nullptr,
            swapChainOut.ReleaseAndGetAddressOf());
    }

    if (SUCCEEDED(hr)) {
        dxgiFactory_->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
        return true;
    }
    return false;
}

bool VideoEngine::ResizeSwapChain(IDXGISwapChain1* swapChain, UINT width, UINT height) {
    if (!swapChain) return false;
    if (d3dContext_) {
        d3dContext_->OMSetRenderTargets(0, nullptr, nullptr);
        d3dContext_->Flush();
    }
    HRESULT hr = swapChain->ResizeBuffers(
        0,
        std::max<UINT>(1, width),
        std::max<UINT>(1, height),
        DXGI_FORMAT_UNKNOWN,
        0);
    return SUCCEEDED(hr);
}

bool VideoEngine::TickVideoFrame() {
    if (!mediaEngine_) return false;
    LONGLONG pts = 0;
    if (mediaEngine_->OnVideoStreamTick(&pts) == S_OK) {
        hasFrame_ = true;
        return true;
    }
    return false;
}

MFVideoNormalizedRect VideoEngine::ComputeAspectFillSourceRect(UINT videoW, UINT videoH, int destW, int destH) {
    MFVideoNormalizedRect src{ 0.0f, 0.0f, 1.0f, 1.0f };
    if (videoW == 0 || videoH == 0 || destW <= 0 || destH <= 0) return src;

    const float videoAspect = static_cast<float>(videoW) / static_cast<float>(videoH);
    const float destAspect = static_cast<float>(destW) / static_cast<float>(destH);

    if (videoAspect > destAspect) {
        float keep = destAspect / videoAspect;
        float margin = (1.0f - keep) * 0.5f;
        src.left = margin;
        src.right = 1.0f - margin;
    } else if (destAspect > videoAspect) {
        float keep = videoAspect / destAspect;
        float margin = (1.0f - keep) * 0.5f;
        src.top = margin;
        src.bottom = 1.0f - margin;
    }
    return src;
}

bool VideoEngine::BlitCurrentFrame(ID3D11Texture2D* backBuffer, const RECT& destRect) {
    if (!mediaEngine_ || !backBuffer || !hasFrame_.load()) return false;

    DWORD vw = 0;
    DWORD vh = 0;
    mediaEngine_->GetNativeVideoSize(&vw, &vh);

    MFVideoNormalizedRect src = ComputeAspectFillSourceRect(
        vw,
        vh,
        destRect.right - destRect.left,
        destRect.bottom - destRect.top);

    MFARGB border{ 0, 0, 0, 255 };
    HRESULT hr = mediaEngine_->TransferVideoFrame(backBuffer, &src, &destRect, &border);
    return SUCCEEDED(hr);
}

bool VideoEngine::HasVideoFrame() const {
    return hasFrame_.load();
}

void VideoEngine::Play() {
    userPaused_ = false;
    if (mediaEngine_) {
        mediaEngine_->Play();
    }
}

void VideoEngine::Pause() {
    userPaused_ = true;
    if (mediaEngine_) {
        mediaEngine_->Pause();
    }
}

bool VideoEngine::IsPaused() const {
    if (mediaEngine_) {
        return mediaEngine_->IsPaused() != FALSE;
    }
    return userPaused_;
}

void VideoEngine::SetMuted(bool muted) {
    muted_ = muted;
    if (mediaEngine_) {
        mediaEngine_->SetMuted(muted ? TRUE : FALSE);
    }
}

bool VideoEngine::IsMuted() const {
    if (mediaEngine_) {
        return mediaEngine_->GetMuted() != FALSE;
    }
    return muted_;
}

bool VideoEngine::GetNativeSize(UINT& width, UINT& height) const {
    width = 0;
    height = 0;
    if (!mediaEngine_) return false;
    DWORD w = 0, h = 0;
    if (SUCCEEDED(mediaEngine_->GetNativeVideoSize(&w, &h)) && w > 0 && h > 0) {
        width = w;
        height = h;
        return true;
    }
    return false;
}

void VideoEngine::NotifyEvent(DWORD event, DWORD_PTR, DWORD) {
    if (event == MF_MEDIA_ENGINE_EVENT_CANPLAY || event == MF_MEDIA_ENGINE_EVENT_LOADEDDATA) {
        ready_ = true;
        if (!userPaused_ && mediaEngine_) {
            mediaEngine_->Play();
        }
    } else if (event == MF_MEDIA_ENGINE_EVENT_ERROR) {
        failed_ = true;
    }
}

} // namespace live
