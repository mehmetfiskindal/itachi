#include "live_common.hpp"

#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kDesktopKeyPath[] = L"Control Panel\\Desktop";

bool FileExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    if (a.back() == L'\\' || a.back() == L'/') return a + b;
    return a + L"\\" + b;
}

std::wstring GetStartMenuProgramsDir() {
    PWSTR path = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Programs, 0, nullptr, &path)) && path) {
        std::wstring result(path);
        CoTaskMemFree(path);
        return result;
    }
    return L"";
}

bool SetRegistryString(HKEY root, const wchar_t* subKey, const wchar_t* name, const std::wstring& value) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, subKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    LONG rc = RegSetValueExW(
        key,
        name,
        0,
        REG_SZ,
        reinterpret_cast<const BYTE*>(value.c_str()),
        static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}

std::wstring GetRegistryString(HKEY root, const wchar_t* subKey, const wchar_t* name) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return L"";
    }
    wchar_t buf[MAX_PATH * 4] = {};
    DWORD size = sizeof(buf);
    DWORD type = 0;
    std::wstring result;
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(buf), &size) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ)) {
        result = buf;
    }
    RegCloseKey(key);
    return result;
}

void DeleteRegistryValue(HKEY root, const wchar_t* subKey, const wchar_t* name) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subKey, 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
        RegDeleteValueW(key, name);
        RegCloseKey(key);
    }
}

bool CreateShortcut(
    const std::wstring& linkPath,
    const std::wstring& targetPath,
    const std::wstring& workingDir,
    const std::wstring& description) {
    live::ComPtr<IShellLinkW> link;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(link.ReleaseAndGetAddressOf())))) {
        return false;
    }
    link->SetPath(targetPath.c_str());
    link->SetWorkingDirectory(workingDir.c_str());
    link->SetDescription(description.c_str());

    live::ComPtr<IPersistFile> pf;
    if (FAILED(link.As(pf))) {
        return false;
    }
    return SUCCEEDED(pf->Save(linkPath.c_str(), TRUE));
}

bool RunProcessWait(const std::wstring& exePath, const std::wstring& args, DWORD* exitCodeOut = nullptr) {
    std::wstring cmdLine = L"\"" + exePath + L"\"";
    if (!args.empty()) {
        cmdLine += L" " + args;
    }

    STARTUPINFOW si{ sizeof(STARTUPINFOW) };
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};

    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    BOOL ok = CreateProcessW(
        exePath.c_str(),
        mutableCmd.data(),
        nullptr,
        nullptr,
        FALSE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi);

    if (!ok) return false;
    WaitForSingleObject(pi.hProcess, 30000);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    if (exitCodeOut) *exitCodeOut = code;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool StartProcessDetached(const std::wstring& exePath, const std::wstring& workingDir) {
    std::wstring cmdLine = L"\"" + exePath + L"\"";
    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    STARTUPINFOW si{ sizeof(STARTUPINFOW) };
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(
        exePath.c_str(),
        mutableCmd.data(),
        nullptr,
        nullptr,
        FALSE,
        DETACHED_PROCESS,
        nullptr,
        workingDir.empty() ? nullptr : workingDir.c_str(),
        &si,
        &pi);

    if (!ok) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

void TerminateProcessesByName(const std::wstring& imageName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;

    DWORD selfPid = GetCurrentProcessId();
    PROCESSENTRY32W pe{ sizeof(PROCESSENTRY32W) };
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID == selfPid) continue;
            if (live::EqualsIgnoreCase(pe.szExeFile, imageName)) {
                HANDLE hProc = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
                if (hProc) {
                    TerminateProcess(hProc, 0);
                    WaitForSingleObject(hProc, 2000);
                    CloseHandle(hProc);
                }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

void StopRunningLive(const std::wstring& installDir) {
    std::wstring wpExe = JoinPath(installDir, L"LiveWallpaper.exe");
    if (FileExists(wpExe)) {
        RunProcessWait(wpExe, L"stop");
        Sleep(300);
    }
    std::wstring localWp = JoinPath(live::GetExeDir(), L"LiveWallpaper.exe");
    if (FileExists(localWp) && !live::EqualsIgnoreCase(localWp, wpExe)) {
        RunProcessWait(localWp, L"stop");
        Sleep(200);
    }
    TerminateProcessesByName(L"LiveWallpaper.exe");
    TerminateProcessesByName(L"LiveApp.exe");
    TerminateProcessesByName(L"Live.scr");
    Sleep(200);
}

void RemoveDirectoryRecursive(const std::wstring& dir) {
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW(JoinPath(dir, L"*").c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            std::wstring item = JoinPath(dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RemoveDirectoryRecursive(item);
            } else {
                SetFileAttributesW(item.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(item.c_str());
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    RemoveDirectoryW(dir.c_str());
}

int DoInstall(const std::wstring& explicitVideo, bool skipStart, bool interactive) {
    std::wstring srcDir = live::GetExeDir();
    std::wstring installDir = live::GetDefaultDataDir();

    std::wstring videoSrc = live::ResolveVideoPath(explicitVideo);
    if (videoSrc.empty()) {
        const wchar_t* msg = L"Video dosyası bulunamadı.\n\nassets\\video.mp4 ekleyin veya LIVE_VIDEO ortam değişkenini ayarlayın.";
        if (interactive) {
            MessageBoxW(nullptr, msg, L"Live Kurulum", MB_OK | MB_ICONWARNING);
        } else {
            std::fprintf(stderr, "Error: video.mp4 not found. Place assets\\video.mp4 or pass --video <path>.\n");
        }
        return 1;
    }

    const wchar_t* bins[] = { L"LiveApp.exe", L"LiveWallpaper.exe", L"Live.scr", L"LiveStill.exe" };
    for (const wchar_t* b : bins) {
        if (!FileExists(JoinPath(srcDir, b))) {
            std::wstring err = std::wstring(L"Eksik derleme dosyası: ") + JoinPath(srcDir, b);
            if (interactive) {
                MessageBoxW(nullptr, err.c_str(), L"Live Kurulum", MB_OK | MB_ICONERROR);
            } else {
                std::fprintf(stderr, "Error: %s\n", live::WideToUtf8(err).c_str());
            }
            return 1;
        }
    }

    std::printf("==> Stopping existing Live instances...\n");
    StopRunningLive(installDir);

    std::printf("==> Installing binaries and media to %s...\n", live::WideToUtf8(installDir).c_str());
    CreateDirectoryW(installDir.c_str(), nullptr);

    for (const wchar_t* b : bins) {
        std::wstring from = JoinPath(srcDir, b);
        std::wstring to = JoinPath(installDir, b);
        if (!live::EqualsIgnoreCase(from, to)) {
            if (!CopyFileW(from.c_str(), to.c_str(), FALSE)) {
                std::fprintf(stderr, "Error: Failed to copy %s\n", live::WideToUtf8(from).c_str());
                return 1;
            }
        }
    }

    // Also copy LiveSetup.exe itself for convenient uninstall later
    wchar_t selfBuf[MAX_PATH * 4] = {};
    if (GetModuleFileNameW(nullptr, selfBuf, static_cast<DWORD>(std::size(selfBuf))) > 0) {
        std::wstring selfDest = JoinPath(installDir, L"LiveSetup.exe");
        if (!live::EqualsIgnoreCase(selfBuf, selfDest)) {
            CopyFileW(selfBuf, selfDest.c_str(), FALSE);
        }
    }

    std::wstring fontSrc = live::FindInterFontPath();
    if (!fontSrc.empty()) {
        std::wstring fontDest = JoinPath(installDir, L"Inter-Regular.ttf");
        if (!live::EqualsIgnoreCase(fontSrc, fontDest)) {
            CopyFileW(fontSrc.c_str(), fontDest.c_str(), FALSE);
        }
    }

    size_t dot = videoSrc.find_last_of(L'.');
    std::wstring ext = (dot != std::wstring::npos) ? videoSrc.substr(dot) : L".mp4";
    for (wchar_t& ch : ext) ch = static_cast<wchar_t>(towlower(ch));
    std::wstring installedVideo = JoinPath(installDir, L"video" + ext);

    for (const wchar_t* oldExt : { L".mp4", L".mov", L".m4v" }) {
        std::wstring oldPath = JoinPath(installDir, std::wstring(L"video") + oldExt);
        if (!live::EqualsIgnoreCase(oldPath, installedVideo) && FileExists(oldPath)) {
            DeleteFileW(oldPath.c_str());
        }
    }
    if (!live::EqualsIgnoreCase(videoSrc, installedVideo)) {
        if (!CopyFileW(videoSrc.c_str(), installedVideo.c_str(), FALSE)) {
            std::fprintf(stderr, "Error: Failed to copy video to %s\n", live::WideToUtf8(installedVideo).c_str());
            return 1;
        }
    }

    std::printf("==> Extracting fallback frame & applying desktop wallpaper + lock screen...\n");
    std::wstring stillExe = JoinPath(installDir, L"LiveStill.exe");
    std::wstring stillPath = JoinPath(installDir, L"wallpaper-still.png");
    DWORD stillCode = 1;
    bool stillOk = RunProcessWait(stillExe, L"\"" + installedVideo + L"\" \"" + stillPath + L"\" --all", &stillCode) && stillCode == 0;
    if (!stillOk) {
        std::fprintf(stderr, "Warning: Fallback wallpaper / lock screen extraction returned code %lu.\n", static_cast<unsigned long>(stillCode));
    }

    std::printf("==> Registering Live.scr as active Windows screen saver...\n");
    std::wstring scrPath = JoinPath(installDir, L"Live.scr");
    SetRegistryString(HKEY_CURRENT_USER, kDesktopKeyPath, L"SCRNSAVE.EXE", scrPath);
    SetRegistryString(HKEY_CURRENT_USER, kDesktopKeyPath, L"ScreenSaveActive", L"1");
    if (GetRegistryString(HKEY_CURRENT_USER, kDesktopKeyPath, L"ScreenSaveTimeOut").empty()) {
        SetRegistryString(HKEY_CURRENT_USER, kDesktopKeyPath, L"ScreenSaveTimeOut", L"300");
    }
    SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, 1, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);

    std::printf("==> Enabling auto-start at Windows login...\n");
    std::wstring wpExe = JoinPath(installDir, L"LiveWallpaper.exe");
    SetRegistryString(HKEY_CURRENT_USER, kRunKeyPath, L"LiveWallpaper", L"\"" + wpExe + L"\"");

    std::printf("==> Creating Start Menu shortcuts...\n");
    std::wstring startMenu = GetStartMenuProgramsDir();
    if (!startMenu.empty()) {
        CreateShortcut(JoinPath(startMenu, L"Live.lnk"), JoinPath(installDir, L"LiveApp.exe"), installDir, L"Live Screen Saver & HUD");
        CreateShortcut(JoinPath(startMenu, L"Live Wallpaper.lnk"), wpExe, installDir, L"Live Desktop Wallpaper");
    }

    if (!skipStart) {
        std::printf("==> Starting LiveWallpaper...\n");
        StartProcessDetached(wpExe, installDir);
    }

    std::printf("\nDone!\n");
    std::printf("  Install dir        : %s\n", live::WideToUtf8(installDir).c_str());
    std::printf("  HUD app            : %s\n", live::WideToUtf8(JoinPath(installDir, L"LiveApp.exe")).c_str());
    std::printf("  Live wallpaper     : %s\n", live::WideToUtf8(wpExe).c_str());
    std::printf("  Screen saver       : %s\n", live::WideToUtf8(scrPath).c_str());
    std::printf("  Fallback & Lock    : %s\n", live::WideToUtf8(stillPath).c_str());

    if (interactive) {
        std::wstring summary =
            L"Live Windows kurulumu tamamlandı!\n\n"
            L"• Canlı duvar kağıdı başlatıldı ve oturum açılışında otomatik çalışacak.\n"
            L"• Masaüstü yedek duvar kağıdı ve kilit ekranı görseli ayarlandı.\n"
            L"• Live.scr Windows ekran koruyucusu olarak etkinleştirildi.\n\n"
            L"Kurulum dizini:\n" + installDir;
        MessageBoxW(nullptr, summary.c_str(), L"Live Kurulum", MB_OK | MB_ICONINFORMATION);
    }
    return 0;
}

int DoUninstall(bool interactive) {
    std::wstring installDir = live::GetDefaultDataDir();
    std::wstring installedScr = JoinPath(installDir, L"Live.scr");

    std::printf("==> Stopping running Live processes...\n");
    StopRunningLive(installDir);

    std::printf("==> Removing startup registry entry...\n");
    DeleteRegistryValue(HKEY_CURRENT_USER, kRunKeyPath, L"LiveWallpaper");

    std::printf("==> Unregistering Live screen saver if active...\n");
    std::wstring curScr = GetRegistryString(HKEY_CURRENT_USER, kDesktopKeyPath, L"SCRNSAVE.EXE");
    if (!curScr.empty() && live::EqualsIgnoreCase(curScr, installedScr)) {
        DeleteRegistryValue(HKEY_CURRENT_USER, kDesktopKeyPath, L"SCRNSAVE.EXE");
        SetRegistryString(HKEY_CURRENT_USER, kDesktopKeyPath, L"ScreenSaveActive", L"0");
        SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, 0, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
    }

    std::printf("==> Removing Start Menu shortcuts...\n");
    std::wstring startMenu = GetStartMenuProgramsDir();
    if (!startMenu.empty()) {
        DeleteFileW(JoinPath(startMenu, L"Live.lnk").c_str());
        DeleteFileW(JoinPath(startMenu, L"Live Wallpaper.lnk").c_str());
    }

    std::printf("==> Removing %s...\n", live::WideToUtf8(installDir).c_str());
    RemoveDirectoryRecursive(installDir);
    live::RefreshSystemWallpaper();

    std::printf("\nUninstalled Live Windows wallpaper, HUD app, and screen saver.\n");
    if (interactive) {
        MessageBoxW(
            nullptr,
            L"Live Windows bileşenleri kaldırıldı.\nİsterseniz Ayarlar -> Kişiselleştirme üzerinden farklı bir duvar kağıdı veya kilit ekranı seçebilirsiniz.",
            L"Live Kaldırma",
            MB_OK | MB_ICONINFORMATION);
    }
    return 0;
}

int DoStatus() {
    std::wstring installDir = live::GetDefaultDataDir();
    bool installed = FileExists(JoinPath(installDir, L"LiveWallpaper.exe"));
    std::wstring scr = GetRegistryString(HKEY_CURRENT_USER, kDesktopKeyPath, L"SCRNSAVE.EXE");
    std::wstring run = GetRegistryString(HKEY_CURRENT_USER, kRunKeyPath, L"LiveWallpaper");
    std::wstring wp = GetRegistryString(HKEY_CURRENT_USER, kDesktopKeyPath, L"WallPaper");

    std::printf("Installed      : %s (%s)\n", installed ? "yes" : "no", live::WideToUtf8(installDir).c_str());
    std::printf("Startup entry  : %s\n", run.empty() ? "(none)" : live::WideToUtf8(run).c_str());
    std::printf("Screen saver   : %s\n", scr.empty() ? "(none)" : live::WideToUtf8(scr).c_str());
    std::printf("Static wall    : %s\n", wp.empty() ? "(none)" : live::WideToUtf8(wp).c_str());
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    live::EnableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    std::wstring command;
    std::wstring explicitVideo;
    bool skipStart = false;

    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if ((live::EqualsIgnoreCase(arg, L"--video") || live::EqualsIgnoreCase(arg, L"-v")) && i + 1 < argc) {
            explicitVideo = argv[++i];
        } else if (live::EqualsIgnoreCase(arg, L"--no-start") || live::EqualsIgnoreCase(arg, L"--skip-start")) {
            skipStart = true;
        } else if (live::EqualsIgnoreCase(arg, L"--help") || live::EqualsIgnoreCase(arg, L"-h")) {
            live::AttachParentConsoleIfNeeded();
            std::printf("Usage: LiveSetup.exe [install|uninstall|status] [--video <path>] [--no-start]\n");
            LocalFree(argv);
            CoUninitialize();
            return 0;
        } else if (!arg.empty() && arg[0] != L'-' && command.empty()) {
            command = arg;
        }
    }
    if (argv) LocalFree(argv);

    int code = 0;
    if (command.empty()) {
        // Interactive mode when double-clicked from Explorer
        bool alreadyInstalled = FileExists(JoinPath(live::GetDefaultDataDir(), L"LiveWallpaper.exe"));
        if (alreadyInstalled) {
            int choice = MessageBoxW(
                nullptr,
                L"Live zaten kurulu.\n\n• EVET: Kurulumu yenile (duvar kağıdı + kilit ekranı + ekran koruyucu)\n• HAYIR: Live kurulumunu kaldır\n• İPTAL: Çıkış",
                L"Live Kurulum",
                MB_YESNOCANCEL | MB_ICONQUESTION);
            if (choice == IDYES) {
                code = DoInstall(explicitVideo, skipStart, true);
            } else if (choice == IDNO) {
                code = DoUninstall(true);
            }
        } else {
            int choice = MessageBoxW(
                nullptr,
                L"Live Windows kurulumu başlatılsın mı?\n\n"
                L"• Canlı duvar kağıdı (otomatik başlatmalı)\n"
                L"• Masaüstü yedek duvar kağıdı\n"
                L"• Windows kilit ekranı görseli\n"
                L"• Windows ekran koruyucusu (Live.scr)\n"
                L"• Başlat Menüsü kısayolları",
                L"Live Kurulum",
                MB_YESNO | MB_ICONQUESTION);
            if (choice == IDYES) {
                code = DoInstall(explicitVideo, skipStart, true);
            }
        }
    } else {
        live::AttachParentConsoleIfNeeded();
        if (live::EqualsIgnoreCase(command, L"install")) {
            code = DoInstall(explicitVideo, skipStart, false);
        } else if (live::EqualsIgnoreCase(command, L"uninstall")) {
            code = DoUninstall(false);
        } else if (live::EqualsIgnoreCase(command, L"status")) {
            code = DoStatus();
        } else {
            std::fprintf(stderr, "Usage: LiveSetup.exe [install|uninstall|status] [--video <path>] [--no-start]\n");
            code = 1;
        }
    }

    CoUninitialize();
    return code;
}
