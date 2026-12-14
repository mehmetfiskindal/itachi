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
npm run install:system:linux    # Ubuntu / GNOME
```

`assets/video.mp4` git tarafından yok sayılır; `git status` içinde görünmez.

## Videoyu repo dışından vermek (`ITACHI_VIDEO`)

Dosyayı `assets/` içine kopyalamak istemiyorsan yolunu ortam değişkeniyle ver:

```sh
ITACHI_VIDEO=~/Movies/arkaplan.mov npm run install:system
ITACHI_VIDEO=~/Videos/arkaplan.mp4 npm run install:system:linux
ITACHI_VIDEO=~/Movies/arkaplan.m4v npm run build:saver
```

Öncelik sırası (`scripts/lib/resolve-video.sh`):

1. `ITACHI_VIDEO` (`.mp4`, `.mov`, `.m4v`)
2. `assets/video.mp4`
3. İkisi de yoksa script, sistemde bir şey değiştirmeden açıklayıcı bir hatayla durur.

`ITACHI_VIDEO` şu komutlarda geçerlidir:

| Komut | Platform |
|---|---|
| `npm run build:saver` / `install:saver` | macOS |
| `npm run build:wallpaper` / `run:wallpaper` | macOS |
| `npm run install:system` | macOS |
| `npm run install:system:linux` | Linux |

Şu komutlar videoyu **doğrudan `assets/` içinden** okur, `ITACHI_VIDEO`'yu tanımaz:

- `npm run build:macos` / `run:macos` (GeaStack HUD uygulaması `assets/` klasörünü
  olduğu gibi paketler; `video.mp4`, yoksa ilk `.mp4/.mov/.m4v` dosyası kullanılır)
- `npm run run:linux`, `run:saver:linux`, `run:wallpaper:linux` (repodan çalıştırma;
  `assets/video.mp4` adı gerekir — ya da `ITACHI_DATA_DIR` ile kurulu veri klasörünü göster)

Bu yüzden en sorunsuz yol: videoyu **`assets/video.mp4`** olarak koymak.

## Videoyu değiştirmek

Yeni videoyu koyduktan sonra ilgili kurulumu yeniden çalıştır; eski kopyaların üzerine
yazılır ve sabit (yedek) duvar kağıdı karesi yeni videodan tekrar çıkarılır.

```sh
cp yeni-video.mp4 assets/video.mp4
npm run install:system          # macOS: .app, .saver ve sabit duvar kağıdı yenilenir
npm run install:system:linux    # Linux: ~/.local/share/itachi/video.mp4 yenilenir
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
