#ifdef __APPLE__

#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <QuartzCore/QuartzCore.h>

#include "host/system.h"

@interface LiveVideoView : NSView
@property (nonatomic, strong) AVQueuePlayer *player;
@property (nonatomic, strong) AVPlayerLooper *looper;
@property (nonatomic, strong) AVPlayerLayer *playerLayer;
@property (nonatomic, strong) id keyMonitor;
@end

@implementation LiveVideoView

- (instancetype)initWithFrame:(NSRect)frameRect videoURL:(NSURL *)videoURL {
  self = [super initWithFrame:frameRect];
  if (self) {
    self.wantsLayer = YES;
    self.layer.backgroundColor = [[NSColor blackColor] CGColor];
    self.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;

    AVAsset *asset = [AVURLAsset URLAssetWithURL:videoURL options:nil];
    AVPlayerItem *item = [AVPlayerItem playerItemWithAsset:asset];
    self.player = [AVQueuePlayer queuePlayerWithItems:@[]];
    self.player.muted = YES;
    self.player.actionAtItemEnd = AVPlayerActionAtItemEndNone;
    self.looper = [AVPlayerLooper playerLooperWithPlayer:self.player templateItem:item];

    self.playerLayer = [AVPlayerLayer playerLayerWithPlayer:self.player];
    self.playerLayer.videoGravity = AVLayerVideoGravityResizeAspectFill;
    self.playerLayer.frame = self.bounds;
    self.playerLayer.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
    [self.layer addSublayer:self.playerLayer];

    [self.player play];
    [self installKeyMonitor];
  }
  return self;
}

- (void)layout {
  [super layout];
  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  self.playerLayer.frame = self.bounds;
  [CATransaction commit];
}

- (void)installKeyMonitor {
  __weak LiveVideoView *weakSelf = self;
  self.keyMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                                          handler:^NSEvent *(NSEvent *event) {
    __strong LiveVideoView *strongSelf = weakSelf;
    if (!strongSelf) return event;

    NSString *chars = [event.charactersIgnoringModifiers lowercaseString];
    if (event.keyCode == 53 || [chars isEqualToString:@"q"]) {
      [NSApp terminate:nil];
      return nil;
    }
    if ([chars isEqualToString:@"m"]) {
      strongSelf.player.muted = !strongSelf.player.muted;
      return nil;
    }
    if (event.keyCode == 49) {
      if (strongSelf.player.rate > 0.0f) {
        [strongSelf.player pause];
      } else {
        [strongSelf.player play];
      }
      return nil;
    }
    if ([chars isEqualToString:@"f"]) {
      [strongSelf.window toggleFullScreen:nil];
      return nil;
    }
    return event;
  }];
}

- (void)dealloc {
  if (self.keyMonitor) {
    [NSEvent removeMonitor:self.keyMonitor];
    self.keyMonitor = nil;
  }
  [self.player pause];
}

@end

namespace {

NSURL *findBundledVideoURL() {
  NSString *resourcePath = [[NSBundle mainBundle] resourcePath];
  if (!resourcePath) return nil;

  NSString *mediaDir = [resourcePath stringByAppendingPathComponent:@"media"];
  NSFileManager *fm = [NSFileManager defaultManager];
  NSString *preferred = [mediaDir stringByAppendingPathComponent:@"video.mp4"];
  if ([fm fileExistsAtPath:preferred]) {
    return [NSURL fileURLWithPath:preferred];
  }
  NSArray<NSString *> *entries = [fm contentsOfDirectoryAtPath:mediaDir error:nil];
  NSArray<NSString *> *sorted = [entries sortedArrayUsingSelector:@selector(localizedStandardCompare:)];

  for (NSString *name in sorted) {
    NSString *ext = [[name pathExtension] lowercaseString];
    if ([ext isEqualToString:@"mp4"] || [ext isEqualToString:@"mov"] || [ext isEqualToString:@"m4v"]) {
      return [NSURL fileURLWithPath:[mediaDir stringByAppendingPathComponent:name]];
    }
  }
  return nil;
}

void attachLiveVideoView(int attemptsRemaining) {
  NSWindow *window = NSApp.windows.firstObject;
  NSView *contentView = window.contentView;
  if (!window || !contentView) {
    if (attemptsRemaining > 0) {
      dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(50 * NSEC_PER_MSEC)),
                     dispatch_get_main_queue(), ^{
        attachLiveVideoView(attemptsRemaining - 1);
      });
    }
    return;
  }

  for (NSView *subview in contentView.subviews) {
    if ([subview isKindOfClass:[LiveVideoView class]]) return;
  }

  NSURL *videoURL = findBundledVideoURL();
  if (!videoURL) {
    NSLog(@"[live] No .mp4/.mov/.m4v asset found in Resources/media");
    return;
  }

  window.backgroundColor = [NSColor blackColor];
  LiveVideoView *videoView = [[LiveVideoView alloc] initWithFrame:contentView.bounds
                                                             videoURL:videoURL];
  NSView *firstSubview = contentView.subviews.firstObject;
  if (firstSubview) {
    [contentView addSubview:videoView positioned:NSWindowBelow relativeTo:firstSubview];
  } else {
    [contentView addSubview:videoView];
  }
  [NSCursor setHiddenUntilMouseMoves:YES];
}

void onSystemStart(const char *) {
  dispatch_async(dispatch_get_main_queue(), ^{
    attachLiveVideoView(40);
  });
}

struct LiveVideoShellRegistrar {
  LiveVideoShellRegistrar() {
    gea::host::system::Shell shell = gea::host::system::shell();
    shell.start = &onSystemStart;
    gea::host::system::install(shell);
  }
};

static LiveVideoShellRegistrar gLiveVideoShellRegistrar;

}  // namespace

#endif  // __APPLE__
