import AppKit
import AVFoundation
import Foundation

guard CommandLine.arguments.count >= 3 else {
    fputs("Usage: swift set-still-wallpaper.swift <video-path> <output-png-path>\n", stderr)
    exit(1)
}

let videoURL = URL(fileURLWithPath: CommandLine.arguments[1])
let outputURL = URL(fileURLWithPath: CommandLine.arguments[2])

guard FileManager.default.fileExists(atPath: videoURL.path) else {
    fputs("Error: Video not found at \(videoURL.path)\n", stderr)
    exit(1)
}

let asset = AVURLAsset(url: videoURL)
let generator = AVAssetImageGenerator(asset: asset)
generator.appliesPreferredTrackTransform = true
generator.requestedTimeToleranceBefore = .positiveInfinity
generator.requestedTimeToleranceAfter = .positiveInfinity

let preferredTime = CMTime(seconds: 1.0, preferredTimescale: 600)
let cgImage: CGImage
do {
    cgImage = try generator.copyCGImage(at: preferredTime, actualTime: nil)
} catch {
    do {
        cgImage = try generator.copyCGImage(at: .zero, actualTime: nil)
    } catch {
        fputs("Error: Failed to extract frame from \(videoURL.path): \(error)\n", stderr)
        exit(1)
    }
}

let rep = NSBitmapImageRep(cgImage: cgImage)
guard let pngData = rep.representation(using: .png, properties: [:]) else {
    fputs("Error: Failed to encode PNG data\n", stderr)
    exit(1)
}

do {
    try FileManager.default.createDirectory(
        at: outputURL.deletingLastPathComponent(),
        withIntermediateDirectories: true
    )
    try pngData.write(to: outputURL, options: .atomic)
} catch {
    fputs("Error: Failed to write \(outputURL.path): \(error)\n", stderr)
    exit(1)
}

let screens = NSScreen.screens
guard !screens.isEmpty else {
    fputs("Warning: No screens detected; saved still image to \(outputURL.path)\n", stderr)
    exit(0)
}

var failed = false
for screen in screens {
    do {
        try NSWorkspace.shared.setDesktopImageURL(outputURL, for: screen, options: [:])
    } catch {
        fputs("Error: Failed to set wallpaper for screen \(screen.localizedName): \(error)\n", stderr)
        failed = true
    }
}

if failed {
    exit(1)
}

print("Set fallback wallpaper on \(screens.count) display(s): \(outputURL.path)")
