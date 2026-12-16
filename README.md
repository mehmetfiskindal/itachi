# Live — Screen Saver & Wallpaper

Animated video screen saver, HUD app, and live wallpaper for **macOS**, **Windows 10/11**, and **Ubuntu Linux (GNOME Wayland & Xorg)**. A standalone GeaStack clock is also available for **Sailfish OS**.

## Video (gerekli)

Repo lisans nedeniyle video içermez. Kendi videonu `assets/video.mp4` olarak koy
veya `LIVE_VIDEO=/yol/video.mp4` ile ver. Ayrıntılar: [docs/ASSETS.md](docs/ASSETS.md).

## Medya yöneticisi

`npm run assets:ui` ile başlat ve [yerel arayüzü](http://127.0.0.1:4178) aç.
Gea arayüzünde cihaz profilini seçip videonun ekran oranına göre kırpılmasını
önizleyebilirsin. **Video ekle** dosyayı `assets/` dizinine kopyalar.
Aynı isimli dosyaların üzerine yazılmaz.

- **Profili kaydet** seçilen videoyu kaynak listesinde ilk sıraya taşır ve
  ayarları `assets/profiles.json` dosyasına yazar.
- **Çıktı hazırla** mevcut ayarlarla dosyayı `dist/managed/` altında üretir.
  İndirme bağlantısı işlem bitince görünür. Bu adım profili kaydetmez.
- **Yeni profil** ile oluşturulan Sailfish profilini paketlemek için
  `LIVE_PROFILE=profil-adi npm run build:sailfish` kullan.

Sunucu yalnızca bu bilgisayardan erişilebilir. Kapatmak için terminalde Ctrl+C
kullan. Sailfish dönüşümü için FFmpeg gerekir.

## macOS

```sh
# Build & run standalone GeaStack HUD app
npm run build:macos
npm run run:macos

# Install persistent live wallpaper, fallback wallpaper & .saver bundle
npm run install:system

# Uninstall
npm run uninstall:system
```

## Windows 10 / 11

### 1. GeaStack + `geatsc` (TypeScript → Yerel Win32 HUD Uygulaması)

macOS ve Sailfish ile aynı `src/index.tsx` + `src/styles.css` TypeScript uygulaması `@geastack/windows` ve `geatsc` ile yerel Windows `.exe` olarak derlenir; arka plandaki donanım hızlandırmalı Media Foundation videosu `native/live_video_win32.cpp` (`gea_win32_host_extension`) tarafından çizilir.

**Gereksinim:** Node.js 22+, LLVM (`clang-cl`, `lld-link`) ve MSVC başlıkları / Windows SDK (`Visual Studio Build Tools` — *Desktop development with C++* + *C++ Clang tools for Windows*):

```bat
npm install
npm run build:windows
npm run run:windows
```

*(PowerShell ExecutionPolicy nedeniyle `npm` engellenirse CMD/Git Bash'te `npm.cmd run build:windows` veya `npx.cmd gea build --target windows` kullan.)*

### 2. Canlı Duvar Kağıdı, Kilit Ekranı & Ekran Koruyucu (`windows/` — C++20)

Canlı masaüstü duvar kağıdı (`LiveWallpaper.exe`), Windows Kilit Ekranı + sabit yedek duvar kağıdı (`LiveStill.exe`), yerel ekran koruyucu (`Live.scr`) ve PowerShell gerektirmeyen kurulum aracı (`LiveSetup.exe`) **C++20 (Win32 + Media Foundation `IMFMediaEngine` + Direct3D 11 + Direct2D/DirectWrite + WIC)** ile derlenir (`dist/windows/`). Node.js, .NET, `wmp.dll`, `mpv` veya `ffmpeg` gerektirmez; çıktı ikilileri statik çalışma zamanıyla bağımsız çalışır.

### Ön koşullar (`windows/` yerel araçlarını derlemek için)

CMake ve bir C++20 derleyicisi (WinLibs MinGW-w64 veya Visual Studio Build Tools):

```powershell
winget install BrechtSanders.WinLibs.POSIX.UCRT
```

### PowerShell olmadan doğrudan kurulum ve çalıştırma (CMD / Git Bash / Çift tıkla)

Derleme sonrasında PowerShell gerekmeden doğrudan `dist/windows/` içindeki yerel ikililer kullanılabilir:

```bat
:: Tam kullanıcı kurulumu (canlı duvar kağıdı + kilit ekranı + yedek duvar kağıdı + ekran koruyucu + otomatik başlatma)
dist\windows\LiveSetup.exe install

:: Kaldırma
dist\windows\LiveSetup.exe uninstall

:: Doğrudan çalıştırma
dist\windows\LiveApp.exe
dist\windows\LiveWallpaper.exe
dist\windows\Live.scr /s
```

*(Dosya Gezgini'nde `dist\windows\LiveSetup.exe` dosyasına çift tıklayarak da görsel kurulum/kaldırma yapabilirsin.)*

### Doğrudan PowerShell ile (Node.js olmadan)

```powershell
# Ortam ve derleme kontrolü
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\check-windows.ps1

# Tüm Windows hedeflerini derle (LiveApp.exe, LiveWallpaper.exe, Live.scr, LiveStill.exe)
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\build-windows.ps1 -Target all

# Bağımsız HUD uygulaması
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\build-windows.ps1 -Target app -Run

# Ekran koruyucu (tam ekran test)
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\build-windows.ps1 -Target saver -Run

# Canlı duvar kağıdı
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\build-windows.ps1 -Target wallpaper -Run

# Kullanıcı düzeyinde tam kurulum (yönetici yetkisi gerekmez)
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\install-system.ps1

# Kaldırma
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\uninstall-system.ps1
```

### `npm` komutları (Node.js kuruluysa)

```powershell
npm run check:windows
npm run build:windows
npm run run:windows
npm run run:saver:windows
npm run run:wallpaper:windows
npm run install:system:windows
npm run uninstall:system:windows
```

### Kurulan bileşenler (`%LOCALAPPDATA%\Live\`)

- `LiveApp.exe` — Bağımsız HUD uygulaması (`ESC`/`Q` çıkış, `M` ses, `SPACE` duraklat, `F` tam ekran, sol tık HUD gizle)
- `LiveWallpaper.exe` — Masaüstü simgelerinin arkasında çalışan çoklu monitör canlı duvar kağıdı (**Windows 11 24H2+ Raised Desktop** ve klasik `WorkerW` uyumlu), sistem tepsisi menüsü, kilit/uyku modunda otomatik duraklatma ve Explorer yeniden başlatma kurtarması
- `Live.scr` — Yerel Windows ekran koruyucusu (`/s` çoklu monitör tam ekran, `/p <HWND>` ayar önizlemesi, `/c` ayar bilgisi)
- `wallpaper-still.png` — Videodan otomatik çıkarılan sabit yedek duvar kağıdı **ve Windows kilit ekranı görseli** (`Windows.System.UserProfile.LockScreen`)
- `LiveSetup.exe` — PowerShell gerektirmeyen yerel kurulum/kaldırma aracı
- Başlat Menüsü kısayolları (`Live`, `Live Wallpaper`) ve girişte otomatik başlatma (`HKCU\...\Run\LiveWallpaper`)

### Canlı Duvar Kağıdı Kontrolü (IPC)

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\live-wallpaper.ps1 status
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\live-wallpaper.ps1 toggle-pause
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\live-wallpaper.ps1 toggle-mute
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\live-wallpaper.ps1 refresh
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\live-wallpaper.ps1 stop
```

## Ubuntu / Linux (GNOME)

### Prerequisites

```sh
sudo apt update && sudo apt install -y mpv ffmpeg socat x11-xserver-utils
```

*(For multi-monitor X11 live wallpaper behind desktop icons, optionally install `xwinwrap`; otherwise `mpv --wid=0` is used automatically.)*

### Run from repo

```sh
# Standalone HUD app (GNOME Wayland & Xorg)
npm run run:linux

# Fullscreen screen saver (exits on any key or mouse movement)
npm run run:saver:linux

# Live wallpaper controller
npm run run:wallpaper:linux
```

### User-level System Install (no `sudo`)

```sh
npm run install:system:linux
```

This installs:
- `~/.local/bin/live-app`, `live-saver`, `live-wallpaper`
- `~/.local/share/live/` (`video.mp4`, `hud.lua`, `saver.lua`, `input.conf`, `wallpaper-still.png`)
- GNOME desktop & lock-screen static fallback wallpaper via `gsettings`
- `~/.local/share/applications/live-screen-saver.desktop` (Ubuntu app launcher)
- `~/.config/systemd/user/live-wallpaper.service` (auto-start on graphical login)

### Live Wallpaper Controls (IPC)

```sh
live-wallpaper toggle-pause
live-wallpaper toggle-mute
live-wallpaper status
live-wallpaper stop
```

### GNOME Wayland vs. Ubuntu on Xorg Note

- **`live-app`** (HUD app) and **`live-saver`** (screen saver) work natively on both **GNOME Wayland** and **Ubuntu on Xorg**.
- **Static wallpaper & lock screen** are applied automatically on GNOME via `gsettings`.
- **Live video wallpaper:** GNOME's Wayland compositor (Mutter) does not implement `wlr-layer-shell`. On **Ubuntu on Xorg**, `live-wallpaper` runs live video natively behind desktop icons. On **GNOME Wayland**, it automatically uses **Hidamari** if installed, or keeps the static GNOME wallpaper active with instructions for **Ubuntu on Xorg** / **Hidamari** / **Hanabi**.

### Uninstall (Linux)

```sh
npm run uninstall:system:linux
```

## Sailfish OS 5.1 — GeaStack Linux

Sailfish uses the same `src/index.tsx` and CSS as macOS. The
`@geastack/linux` Sailfish target compiles the app to C++ and renders it
fullscreen with SDL2. Tap the background to toggle the clock. Tap
**Duraklat** or **Oynat** to pause or resume. This is a foreground app.
It leaves the system wallpaper and lock screen unchanged.

Install the locked npm dependencies with `npm ci`, provide FFmpeg and
`assets/video.mp4` or set `LIVE_VIDEO`. For a standard build, install
`sfdk` with the SailfishOS-5.1.0.11 target for your architecture.

```sh
npm run assets                            # list profiles and selected files
npm run prepare:sailfish                  # generate the CMake project only
LIVE_PROFILE=sailfish-fit npm run build:sailfish  # use assets/sailfish_fit.mp4
npm run build:sailfish                    # aarch64
SAILFISH_ARCH=armv7hl npm run build:sailfish
SAILFISH_ARCH=i486 npm run build:sailfish # emulator
```

The generated project is under
`dist/sailfish/<arch>/linux/targets/sailfish-os/build/live-<arch>/project`.
Look in its `RPMS/` folder after an sfdk build. Set `SFDK_BIN` for a custom SDK path.

On an ARM64 Mac without sfdk, the aarch64 build uses the local Podman
development kit. It expects an existing `localhost/sailfish-arm64-probe:local`
image and a `sailfish-5.1.0.11-aarch64-probe` SDK volume (overrides
`SAILFISH_IMAGE` and `SAILFISH_VOLUME`). Missing build RPMs are fetched from
the Sailfish release repository into `dist/sdk` and checked against
`linux/sailfish/sdk.sha256`. The build uses a disposable copy of the SDK
without network access. Its output is in `dist/sailfish/RPMS/`.

The Sailfish build converts the selected clip into a silent, center-cropped
GIF at 12 fps. The default profile uses 360×840. Short clips keep build memory and package size down.
The RPM contains this animation. Only redistribute media you have rights to share.

### ARM64 cihaz kurulumu

Sailfish geliştirici modunda SSH erişimini aç. Mac ve telefon aynı ağdayken
aşağıdaki örnekteki adresi telefonun geliştirici ayarlarında görünen adresle değiştir.

```sh
npm run build:sailfish
npm run install:sailfish -- defaultuser@192.0.2.15
```

Kurulum komutu mevcut ARM64 RPM’ini kullanır. Cihazın işletim sistemini ve
mimarisini kontrol eder, paketi Downloads altında bir alt dizine aktarır,
SHA-256 değerini doğrular ve PackageKit ile yerel kurulumu başlatır.
Parola gerekiyorsa doğrudan SSH istemine gir. Başarılı kurulumdan sonra
`rpm -V harbour-gea-live` paket dosyalarını denetler.
