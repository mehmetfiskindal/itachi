# Assets Rehberi — Kendi Videonu Kullanma

Bu repo **hiçbir video dosyası içermez.** Ekran koruyucu, canlı duvar kağıdı ve HUD
uygulaması için kullanılan video, telif / lisans sorunu yaratabileceğinden
`.gitignore` ile repo dışında tutulur. Her kullanıcı kendi videosunu ekler.

> Kullanacağın videoyu yayma / kullanma hakkın olduğundan emin ol: kendi çektiğin,
> açık lisanslı (ör. CC0, CC-BY — atıf şartlarına uyarak) veya lisansını satın
> aldığın içerik kullan. Bu dosyaları repoya **commit etme.**

## Hızlı başlangıç

```sh
# 1. Videonu assets klasörüne "video.mp4" adıyla koy
cp ~/Downloads/benim-videom.mp4 assets/video.mp4

# 2. Platformuna göre derle / kur
npm run install:system          # macOS
npm run install:system:windows  # Windows 10/11 (veya scripts\windows\install-system.ps1)
npm run install:system:linux    # Ubuntu / GNOME
```

`assets/video.mp4` git tarafından yok sayılır; `git status` içinde görünmez.

## Videoyu repo dışından vermek (`LIVE_VIDEO`)

Dosyayı `assets/` içine kopyalamak istemiyorsan yolunu ortam değişkeniyle ver:

```sh
LIVE_VIDEO=~/Movies/arkaplan.mov npm run install:system
LIVE_VIDEO=~/Videos/arkaplan.mp4 npm run install:system:linux
LIVE_VIDEO=~/Movies/arkaplan.m4v npm run build:saver
```

Windows PowerShell'de:

```powershell
$env:LIVE_VIDEO = "C:\Users\ad\Videos\arkaplan.mp4"
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\windows\install-system.ps1
```

## Cihaz profilleri

[assets/profiles.json](../assets/profiles.json) her profil için kaynak dosyalarını
öncelik sırasıyla tanımlar. Dosya adları `assets/` klasörüne göredir. İlk bulunan
dosya kullanılır. `LIVE_VIDEO` belirtilirse yalnızca o dosya denenir.

| Profil | Sırasıyla denenen dosyalar | Çıktı |
|---|---|---|
| `desktop` | video.mp4 | Orijinal video |
| `sailfish` | sailfish_21_9.mp4 → sailfish_fit.mp4 → video.mp4 | 360×840 |
| `sailfish-fit` | sailfish_fit.mp4 | 360×840 |
| `sailfish-16-9` | video.mp4 | 360×640 |

```sh
npm run assets
npm run assets -- resolve sailfish
npm run assets -- prepare sailfish-fit
LIVE_PROFILE=sailfish-fit npm run build:sailfish
LIVE_VIDEO="/video/özel klip.mp4" npm run build:macos
npm run test:assets
```

Profil seçimi derleme sırasında yapılır. Sailfish varsayılan olarak `sailfish`
profilini kullanır. Diğer ekranlar için yeni bir profil eklerken `target` alanını
`sailfish` olarak ayarla ve `sources`, `width`, `height`, `fps` alanlarını gir.
FFmpeg görüntüyü merkezden kırpar ve sessiz GIF üretir. `sailfish-fit` önceden
hazırlanmış fit dosyasını seçer. Tüm profiller aynı uygulama kimliğini kullanır.
Yeni derleme aynı mimaride önceki RPM'in üzerine yazabilir.

`prepare` çıktıları `dist/managed/<profil>/` altında tutulur. macOS uygulaması
için npm komutları sadece seçilen videoyu `dist/managed/desktop/` dizinine
hazırlar. Doğrudan Gea CLI kullanacaksan önce `npm run assets -- prepare desktop`
çalıştır. macOS ekran koruyucu, duvar kâğıdı, Ubuntu kurulumu ve repodan
çalıştırılan Linux betikleri de masaüstü profilini kullanır. Linux'ta
`LIVE_DATA_DIR` ile kurulu bir dizin seçildiğinde oradaki video önceliklidir.
Kurulu Linux başlatıcıları Node.js gerektirmez.

## Videoyu değiştirmek

Yeni videoyu koyduktan sonra ilgili kurulumu yeniden çalıştır; eski kopyaların üzerine
yazılır ve sabit (yedek) duvar kağıdı karesi yeni videodan tekrar çıkarılır.

```sh
cp yeni-video.mp4 assets/video.mp4
npm run install:system          # macOS: .app, .saver ve sabit duvar kağıdı yenilenir
npm run install:system:linux    # Linux: ~/.local/share/live/video.mp4 yenilenir
```

Sadece ekran koruyucuyu yenilemek için: `npm run install:saver`.
Sadece HUD uygulaması için: `npm run build:macos`.

## Önerilen video özellikleri

- **Format:** H.264 veya HEVC (H.265) kodekli `.mp4` (macOS'ta `.mov` / `.m4v` da olur)
- **Çözünürlük:** ekranına yakın (1920×1080 veya 2560×1440); tam ekrana kırpılarak
  (aspect fill) yerleştirilir
- **Ses:** gerekmez, oynatıcılar sessiz çalışır
- **Süre:** sonsuz döngüde oynatılır; başı ve sonu birbirine bağlanan kısa bir klip
  (10–30 sn) en iyi sonucu verir
- **Boyut:** canlı duvar kağıdı sürekli çalıştığı için makul bit hızı (ör. 5–10 Mbps)
  pil ve CPU için daha iyidir

Gerekirse `ffmpeg` ile dönüştür:

```sh
ffmpeg -i girdi.mov -c:v libx264 -crf 22 -preset slow -an -movflags +faststart assets/video.mp4
```

## Diğer asset'ler

- `assets/fonts/Inter-Regular.ttf` — SIL Open Font License altında; repoda kalır.
- `assets/` altına koyduğun `.mp4 .mov .m4v .webm .mkv` dosyalarının hepsi yok sayılır.
  Repoya eklenmesi gereken yeni bir asset (ör. ikon) lisansı uygunsa normal şekilde
  commit edilebilir.

## Katkıda bulunanlar için

- Medya dosyasını yanlışlıkla eklediysen: `git rm --cached assets/<dosya>`
- Bir dosyanın neden yok sayıldığını görmek için: `git check-ignore -v assets/<dosya>`
- `git add -f` ile `.gitignore`'u aşarak video **eklemeyin.**
