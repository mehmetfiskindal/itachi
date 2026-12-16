# Live — Screen Saver & Wallpaper

Animated video screen saver, HUD app, and live wallpaper for **macOS** and **Ubuntu Linux (GNOME Wayland & Xorg)**. A standalone GeaStack clock is also available for **Sailfish OS**.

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
