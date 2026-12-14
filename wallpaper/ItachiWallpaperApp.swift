import AppKit
import AVFoundation
import QuartzCore

final class WallpaperVideoView: NSView {
    private let playerLayer: AVPlayerLayer

    init(frame: NSRect, player: AVQueuePlayer) {
        self.playerLayer = AVPlayerLayer(player: player)
        super.init(frame: frame)
        wantsLayer = true
        layer?.backgroundColor = NSColor.black.cgColor
        autoresizingMask = [.width, .height]

        playerLayer.videoGravity = .resizeAspectFill
        playerLayer.frame = bounds
        playerLayer.autoresizingMask = [.layerWidthSizable, .layerHeightSizable]
        layer?.addSublayer(playerLayer)
    }

    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    override func layout() {
        super.layout()
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        playerLayer.frame = bounds
        CATransaction.commit()
    }
}

final class WallpaperController: NSObject, NSApplicationDelegate {
    private var windows: [NSWindow] = []
    private var player: AVQueuePlayer?
    private var looper: AVPlayerLooper?
    private var statusItem: NSStatusItem?
    private var playPauseItem: NSMenuItem?
    private var muteItem: NSMenuItem?
    private var userPaused = false

    func applicationDidFinishLaunching(_ notification: Notification) {
        setupPlayer()
        setupStatusBar()
        rebuildWindows()

        NotificationCenter.default.addObserver(
            self,
            selector: #selector(screensChanged),
            name: NSApplication.didChangeScreenParametersNotification,
            object: nil
        )

        let wsCenter = NSWorkspace.shared.notificationCenter
        wsCenter.addObserver(
            self,
            selector: #selector(screenDidSleep),
            name: NSWorkspace.screensDidSleepNotification,
            object: nil
        )
        wsCenter.addObserver(
            self,
            selector: #selector(screenDidWake),
            name: NSWorkspace.screensDidWakeNotification,
            object: nil
        )
    }

    private func findVideoURL() -> URL? {
        guard let resourceURL = Bundle.main.resourceURL else { return nil }
        let mediaDir = resourceURL.appendingPathComponent("media", isDirectory: true)
        let preferred = mediaDir.appendingPathComponent("video.mp4")
        if FileManager.default.fileExists(atPath: preferred.path) {
            return preferred
        }
        guard let items = try? FileManager.default.contentsOfDirectory(
            at: mediaDir,
            includingPropertiesForKeys: nil,
            options: [.skipsHiddenFiles]
        ) else {
            return nil
        }
        let validExts: Set<String> = ["mp4", "mov", "m4v"]
        return items
            .sorted { $0.lastPathComponent.localizedStandardCompare($1.lastPathComponent) == .orderedAscending }
            .first { validExts.contains($0.pathExtension.lowercased()) }
    }

    private func setupPlayer() {
        guard let url = findVideoURL() else {
            NSLog("[ItachiWallpaper] No video asset found in Resources/media")
            return
        }
        let asset = AVURLAsset(url: url)
        let item = AVPlayerItem(asset: asset)
        let queuePlayer = AVQueuePlayer()
        queuePlayer.isMuted = true
        queuePlayer.actionAtItemEnd = .none
        queuePlayer.preventsDisplaySleepDuringVideoPlayback = false

        let playerLooper = AVPlayerLooper(player: queuePlayer, templateItem: item)
        self.player = queuePlayer
        self.looper = playerLooper
        queuePlayer.play()
    }

    private func setupStatusBar() {
        let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
        item.button?.title = "◉"
        item.button?.toolTip = "Itachi Live Wallpaper"

        let menu = NSMenu()
        let titleItem = NSMenuItem(title: "Itachi Live Wallpaper", action: nil, keyEquivalent: "")
        titleItem.isEnabled = false
        menu.addItem(titleItem)
        menu.addItem(.separator())

        let playPause = NSMenuItem(title: "Duraklat", action: #selector(togglePlayPause), keyEquivalent: "p")
        playPause.target = self
        menu.addItem(playPause)
        self.playPauseItem = playPause

        let mute = NSMenuItem(title: "Sesi Aç", action: #selector(toggleMute), keyEquivalent: "m")
        mute.target = self
        menu.addItem(mute)
        self.muteItem = mute

        menu.addItem(.separator())
        let quit = NSMenuItem(title: "Çıkış", action: #selector(quitApp), keyEquivalent: "q")
        quit.target = self
        menu.addItem(quit)

        item.menu = menu
        self.statusItem = item
    }

    private func rebuildWindows() {
        for window in windows {
            window.orderOut(nil)
        }
        windows.removeAll()

        guard let player = self.player else { return }

        let desktopLevel = NSWindow.Level(rawValue: Int(CGWindowLevelForKey(.desktopWindow)))
        for screen in NSScreen.screens {
            let window = NSWindow(
                contentRect: screen.frame,
                styleMask: [.borderless],
                backing: .buffered,
                defer: false,
                screen: screen
            )
            window.setFrame(screen.frame, display: true)
            window.level = desktopLevel
            window.collectionBehavior = [.canJoinAllSpaces, .stationary, .ignoresCycle, .fullScreenAuxiliary]
            window.ignoresMouseEvents = true
            window.isOpaque = true
            window.hasShadow = false
            window.backgroundColor = .black
            window.isReleasedWhenClosed = false

            let view = WallpaperVideoView(frame: NSRect(origin: .zero, size: screen.frame.size), player: player)
            window.contentView = view
            window.orderBack(nil)
            windows.append(window)
        }
    }

    @objc private func screensChanged() {
        rebuildWindows()
    }

    @objc private func screenDidSleep() {
        player?.pause()
    }

    @objc private func screenDidWake() {
        if !userPaused {
            player?.play()
        }
    }

    @objc private func togglePlayPause() {
        guard let player = self.player else { return }
        if userPaused {
            userPaused = false
            player.play()
            playPauseItem?.title = "Duraklat"
        } else {
            userPaused = true
            player.pause()
            playPauseItem?.title = "Oynat"
        }
    }

    @objc private func toggleMute() {
        guard let player = self.player else { return }
        player.isMuted.toggle()
        muteItem?.title = player.isMuted ? "Sesi Aç" : "Sesi Kapat"
    }

    @objc private func quitApp() {
        NSApp.terminate(nil)
    }
}

@main
struct ItachiWallpaperMain {
    static func main() {
        let app = NSApplication.shared
        app.setActivationPolicy(.accessory)
        let delegate = WallpaperController()
        app.delegate = delegate
        withExtendedLifetime(delegate) {
            app.run()
        }
    }
}
