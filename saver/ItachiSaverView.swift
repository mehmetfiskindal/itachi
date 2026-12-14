import AppKit
import AVFoundation
import QuartzCore
import ScreenSaver

@objc(ItachiSaverView)
public final class ItachiSaverView: ScreenSaverView {
    private var player: AVQueuePlayer?
    private var looper: AVPlayerLooper?
    private var playerLayer: AVPlayerLayer?

    public override init?(frame: NSRect, isPreview: Bool) {
        super.init(frame: frame, isPreview: isPreview)
        commonInit()
    }

    public required init?(coder: NSCoder) {
        super.init(coder: coder)
        commonInit()
    }

    private func commonInit() {
        animationTimeInterval = 1.0 / 60.0
        wantsLayer = true
        layer?.backgroundColor = NSColor.black.cgColor
        setupPlayer()
    }

    private func findVideoURL() -> URL? {
        let bundle = Bundle(for: type(of: self))
        guard let resourceURL = bundle.resourceURL else { return nil }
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
        guard let url = findVideoURL() else { return }

        let asset = AVURLAsset(url: url)
        let item = AVPlayerItem(asset: asset)
        let queuePlayer = AVQueuePlayer()
        queuePlayer.isMuted = true
        queuePlayer.actionAtItemEnd = .none

        let playerLooper = AVPlayerLooper(player: queuePlayer, templateItem: item)
        let videoLayer = AVPlayerLayer(player: queuePlayer)
        videoLayer.videoGravity = .resizeAspectFill
        videoLayer.frame = bounds
        videoLayer.autoresizingMask = [.layerWidthSizable, .layerHeightSizable]

        layer?.addSublayer(videoLayer)

        self.player = queuePlayer
        self.looper = playerLooper
        self.playerLayer = videoLayer
    }

    public override func layout() {
        super.layout()
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        playerLayer?.frame = bounds
        CATransaction.commit()
    }

    public override func startAnimation() {
        super.startAnimation()
        player?.play()
    }

    public override func stopAnimation() {
        player?.pause()
        super.stopAnimation()
    }

    public override var hasConfigureSheet: Bool { false }
}
