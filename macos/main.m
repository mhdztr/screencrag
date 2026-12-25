/*
 * ScreenCrag — macOS Native Port (Cocoa + CoreGraphics + Carbon Hotkeys)
 *
 * Targets ONLY the built-in internal MacBook display (CGDisplayIsBuiltin) by default,
 * renders pixel-exact procedural broken-LCD damage via core/damage_renderer.c,
 * provides click-through overlay, subtle hardware flicker, menu bar NSStatusItem,
 * global hotkeys (Ctrl+Option+Shift+B/M/Q), Unix socket IPC, and LaunchAgent autostart.
 */

#import <Carbon/Carbon.h>
#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>
#import <QuartzCore/QuartzCore.h>

#include "../core/damage_renderer.h"
#include "../core/settings.h"

#include <fcntl.h>
#include <mach-o/dyld.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define NUM_FLICKER_FRAMES 4
#define HOTKEY_SIG 'SCRG'
#define HOTKEY_ID_TOGGLE 1
#define HOTKEY_ID_MODE   2
#define HOTKEY_ID_QUIT   3

static int rand_range(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + (rand() % (hi - lo));
}

static void get_socket_path(char *out, size_t len) {
    snprintf(out, len, "/tmp/screencrag-%u.sock", (unsigned)getuid());
}

static NSString *get_launch_agent_path(void) {
    return [NSHomeDirectory() stringByAppendingPathComponent:
        @"Library/LaunchAgents/com.screencrag.agent.plist"];
}

static bool launch_agent_is_enabled(void) {
    return [[NSFileManager defaultManager] fileExistsAtPath:get_launch_agent_path()];
}

static void launch_agent_set_enabled(bool enable) {
    NSString *path = get_launch_agent_path();
    NSFileManager *fm = [NSFileManager defaultManager];
    if (!enable) {
        [fm removeItemAtPath:path error:nil];
        return;
    }

    [fm createDirectoryAtPath:[path stringByDeletingLastPathComponent]
  withIntermediateDirectories:YES attributes:nil error:nil];

    char exe[1024];
    uint32_t sz = sizeof(exe);
    NSString *exePath = nil;
    if (_NSGetExecutablePath(exe, &sz) == 0) {
        char realp[PATH_MAX];
        if (realpath(exe, realp)) {
            exePath = [NSString stringWithUTF8String:realp];
        } else {
            exePath = [NSString stringWithUTF8String:exe];
        }
    } else {
        exePath = [[NSProcessInfo processInfo].arguments firstObject];
    }

    NSDictionary *plist = @{
        @"Label": @"com.screencrag.agent",
        @"ProgramArguments": @[exePath],
        @"RunAtLoad": @YES,
        @"KeepAlive": @NO,
    };
    [plist writeToFile:path atomically:YES];
}

static int send_ipc_command(const char *cmd, char *resp_buf, size_t resp_len) {
    char sock_path[108];
    get_socket_path(sock_path, sizeof(sock_path));

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock_path);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }

    if (write(fd, cmd, strlen(cmd)) < 0) {
        close(fd);
        return -1;
    }
    shutdown(fd, SHUT_WR);

    if (resp_buf && resp_len > 0) {
        ssize_t n = read(fd, resp_buf, resp_len - 1);
        resp_buf[n > 0 ? n : 0] = '\0';
    }
    close(fd);
    return 0;
}

static CGImageRef create_cgimage_from_bgra(const uint8_t *bgra, int w, int h) {
    if (!bgra || w <= 0 || h <= 0) return NULL;
    size_t nbytes = (size_t)w * (size_t)h * 4;
    CFDataRef data = CFDataCreate(kCFAllocatorDefault, bgra, (CFIndex)nbytes);
    if (!data) return NULL;

    CGDataProviderRef provider = CGDataProviderCreateWithCFData(data);
    CFRelease(data);
    if (!provider) return NULL;

    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGBitmapInfo bi = (CGBitmapInfo)kCGBitmapByteOrder32Little | (CGBitmapInfo)kCGImageAlphaPremultipliedFirst;
    CGImageRef img = CGImageCreate(
        (size_t)w, (size_t)h, 8, 32, (size_t)w * 4,
        cs, bi, provider, NULL, false, kCGRenderingIntentDefault);

    CGColorSpaceRelease(cs);
    CGDataProviderRelease(provider);
    return img;
}

/* ============================================================================
 * App Delegate
 * ============================================================================ */

@interface ScreenCragDelegate : NSObject <NSApplicationDelegate> {
@public
    sc_settings_t settings;
    bool effectEnabled;
    bool inFlickerPulse;
    int flickerStepsRemaining;

    NSWindow *overlayWindow;
    NSView *overlayView;
    NSScreen *targetScreen;
    NSString *targetName;
    int bufW;
    int bufH;
    CGFloat backingScale;

    CGImageRef baseImage;
    CGImageRef flickerImages[NUM_FLICKER_FRAMES];

    NSTimer *flickerTimer;

    NSStatusItem *statusItem;
    NSMenuItem *miToggle;
    NSMenuItem *miModes[SC_MODE_COUNT];
    NSMenuItem *miFlicker;
    NSMenuItem *miStartup;

    EventHotKeyRef hkToggle;
    EventHotKeyRef hkMode;
    EventHotKeyRef hkQuit;

    int ipcFd;
    dispatch_source_t ipcSource;
    char sockPath[108];
}

- (void)refreshDisplayAndRender:(BOOL)forceRebuild;
- (void)toggleEffect;
- (void)setEffect:(BOOL)enabled;
- (void)setMode:(sc_damage_mode_t)mode;
- (void)cycleMode;
- (void)setFlicker:(BOOL)enabled;
- (void)quitApp;
@end

static ScreenCragDelegate *g_delegate = nil;

static OSStatus hotkey_handler(EventHandlerCallRef nextHandler, EventRef theEvent, void *userData) {
    (void)nextHandler;
    (void)userData;
    EventHotKeyID hkID;
    GetEventParameter(theEvent, kEventParamDirectObject, typeEventHotKeyID, NULL, sizeof(hkID), NULL, &hkID);
    if (!g_delegate) return noErr;

    if (hkID.id == HOTKEY_ID_TOGGLE) [g_delegate toggleEffect];
    else if (hkID.id == HOTKEY_ID_MODE) [g_delegate cycleMode];
    else if (hkID.id == HOTKEY_ID_QUIT) [g_delegate quitApp];
    return noErr;
}

@implementation ScreenCragDelegate

- (instancetype)init {
    self = [super init];
    if (self) {
        sc_settings_default(&settings);
        effectEnabled = true;
        ipcFd = -1;
        backingScale = 1.0;
    }
    return self;
}

- (void)freeImages {
    if (baseImage) { CGImageRelease(baseImage); baseImage = NULL; }
    for (int i = 0; i < NUM_FLICKER_FRAMES; i++) {
        if (flickerImages[i]) { CGImageRelease(flickerImages[i]); flickerImages[i] = NULL; }
    }
    bufW = 0;
    bufH = 0;
}

- (void)rebuildFramesWidth:(int)w height:(int)h {
    [self freeImages];
    if (w <= 0 || h <= 0) return;

    size_t nbytes = (size_t)w * (size_t)h * 4;
    uint8_t *tmp = (uint8_t *)malloc(nbytes);
    if (!tmp) return;

    sc_render_panel_damage(tmp, w, h, settings.mode, 0, 0);
    baseImage = create_cgimage_from_bgra(tmp, w, h);

    static const int variants[NUM_FLICKER_FRAMES] = { 1, 2, 3, 1 };
    static const int seeds[NUM_FLICKER_FRAMES]    = { 11, 23, 37, 59 };
    for (int i = 0; i < NUM_FLICKER_FRAMES; i++) {
        sc_render_panel_damage(tmp, w, h, settings.mode, variants[i], seeds[i]);
        flickerImages[i] = create_cgimage_from_bgra(tmp, w, h);
    }

    free(tmp);
    bufW = w;
    bufH = h;
}

- (void)presentImage:(CGImageRef)img {
    if (!overlayView || !overlayView.layer) return;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    overlayView.layer.contentsScale = backingScale;
    overlayView.layer.contents = (__bridge id)img;
    [CATransaction commit];
}

- (NSScreen *)detectTargetScreen:(NSString **)outName {
    NSArray<NSScreen *> *screens = [NSScreen screens];
    const char *ovr = settings.monitor_override;
    bool hasOverride = (ovr[0] != '\0' && strcasecmp(ovr, "auto") != 0);

    if (hasOverride) {
        if (strcasecmp(ovr, "primary") == 0 && screens.count > 0) {
            if (outName) *outName = @"primary";
            return screens[0];
        }
        char *endp = NULL;
        long idx = strtol(ovr, &endp, 10);
        if (endp && *endp == '\0' && idx >= 0 && (NSUInteger)idx < screens.count) {
            if (outName) *outName = [NSString stringWithFormat:@"screen-%ld", idx];
            return screens[(NSUInteger)idx];
        }
    }

    for (NSScreen *scr in screens) {
        NSNumber *num = scr.deviceDescription[@"NSScreenNumber"];
        if (!num) continue;
        CGDirectDisplayID did = (CGDirectDisplayID)[num unsignedIntValue];
        if (hasOverride) {
            NSString *lname = scr.localizedName ?: @"";
            if ([lname caseInsensitiveCompare:[NSString stringWithUTF8String:ovr]] == NSOrderedSame) {
                if (outName) *outName = lname;
                return scr;
            }
        } else if (CGDisplayIsBuiltin(did)) {
            if (outName) *outName = scr.localizedName ?: @"Built-in Display";
            return scr;
        }
    }
    return nil;
}

- (void)ensureOverlayWindowForFrame:(NSRect)frame {
    if (!overlayWindow) {
        overlayWindow = [[NSWindow alloc]
            initWithContentRect:frame
                      styleMask:NSWindowStyleMaskBorderless
                        backing:NSBackingStoreBuffered
                          defer:NO];
        overlayWindow.opaque = NO;
        overlayWindow.backgroundColor = [NSColor clearColor];
        overlayWindow.hasShadow = NO;
        overlayWindow.ignoresMouseEvents = YES;
        overlayWindow.level = NSScreenSaverWindowLevel;
        overlayWindow.collectionBehavior =
            NSWindowCollectionBehaviorCanJoinAllSpaces |
            NSWindowCollectionBehaviorStationary |
            NSWindowCollectionBehaviorFullScreenAuxiliary |
            NSWindowCollectionBehaviorIgnoresCycle;

        overlayView = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, frame.size.width, frame.size.height)];
        overlayView.wantsLayer = YES;
        overlayView.layer.contentsGravity = kCAGravityResize;
        overlayView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        overlayWindow.contentView = overlayView;
    } else {
        [overlayWindow setFrame:frame display:NO];
    }
}

- (void)refreshDisplayAndRender:(BOOL)forceRebuild {
    NSString *name = nil;
    NSScreen *scr = [self detectTargetScreen:&name];
    targetScreen = scr;
    targetName = name;

    if (!scr) {
        [overlayWindow orderOut:nil];
        [self updateTrayUI];
        return;
    }

    NSRect frame = scr.frame;
    CGFloat scale = scr.backingScaleFactor > 0.0 ? scr.backingScaleFactor : 1.0;
    backingScale = scale;
    int physW = (int)llround(frame.size.width * scale);
    int physH = (int)llround(frame.size.height * scale);

    if (forceRebuild || physW != bufW || physH != bufH || !baseImage) {
        [self rebuildFramesWidth:physW height:physH];
    }

    if (effectEnabled && baseImage) {
        [self ensureOverlayWindowForFrame:frame];
        [self presentImage:baseImage];
        [overlayWindow orderFrontRegardless];
    } else {
        [overlayWindow orderOut:nil];
    }

    [self updateTrayUI];
}

- (void)stopFlickerTimer {
    if (flickerTimer) {
        [flickerTimer invalidate];
        flickerTimer = nil;
    }
    inFlickerPulse = false;
    flickerStepsRemaining = 0;
}

- (void)scheduleNextFlicker {
    [self stopFlickerTimer];
    if (!effectEnabled || !settings.flicker_enabled) return;
    NSTimeInterval sec = (double)rand_range(2800, 9500) / 1000.0;
    flickerTimer = [NSTimer scheduledTimerWithTimeInterval:sec
                                                    target:self
                                                  selector:@selector(onFlickerTick:)
                                                  userInfo:nil
                                                   repeats:NO];
}

- (void)onFlickerTick:(NSTimer *)timer {
    (void)timer;
    flickerTimer = nil;
    if (!effectEnabled || !settings.flicker_enabled || !baseImage) return;

    if (!inFlickerPulse) {
        inFlickerPulse = true;
        flickerStepsRemaining = rand_range(1, 3);
        int pick = rand_range(0, NUM_FLICKER_FRAMES);
        if (flickerImages[pick]) [self presentImage:flickerImages[pick]];
        NSTimeInterval sec = (double)rand_range(45, 115) / 1000.0;
        flickerTimer = [NSTimer scheduledTimerWithTimeInterval:sec target:self selector:@selector(onFlickerTick:) userInfo:nil repeats:NO];
    } else if (flickerStepsRemaining > 1) {
        flickerStepsRemaining--;
        if (((double)rand() / (double)RAND_MAX) < 0.45) {
            [self presentImage:baseImage];
        } else {
            int pick = rand_range(0, NUM_FLICKER_FRAMES);
            if (flickerImages[pick]) [self presentImage:flickerImages[pick]];
        }
        NSTimeInterval sec = (double)rand_range(40, 85) / 1000.0;
        flickerTimer = [NSTimer scheduledTimerWithTimeInterval:sec target:self selector:@selector(onFlickerTick:) userInfo:nil repeats:NO];
    } else {
        [self presentImage:baseImage];
        [self scheduleNextFlicker];
    }
}

- (void)setEffect:(BOOL)enabled {
    effectEnabled = enabled;
    if (enabled) {
        [self refreshDisplayAndRender:(baseImage == NULL)];
        [self scheduleNextFlicker];
    } else {
        [self stopFlickerTimer];
        [overlayWindow orderOut:nil];
        [self updateTrayUI];
    }
}

- (void)toggleEffect {
    [self setEffect:!effectEnabled];
}

- (void)setMode:(sc_damage_mode_t)mode {
    if (mode < 0 || mode >= SC_MODE_COUNT) return;
    settings.mode = mode;
    sc_settings_save(&settings);
    [self refreshDisplayAndRender:YES];
    if (effectEnabled && settings.flicker_enabled) {
        [self scheduleNextFlicker];
    }
}

- (void)cycleMode {
    sc_damage_mode_t next = (sc_damage_mode_t)(((int)settings.mode + 1) % SC_MODE_COUNT);
    [self setMode:next];
}

- (void)setFlicker:(BOOL)enabled {
    settings.flicker_enabled = enabled;
    sc_settings_save(&settings);
    if (enabled && effectEnabled) {
        [self scheduleNextFlicker];
    } else {
        [self stopFlickerTimer];
        if (effectEnabled && baseImage) [self presentImage:baseImage];
    }
    [self updateTrayUI];
}

/* ============================================================================
 * Menu Bar Status Item
 * ============================================================================ */

- (NSImage *)makeStatusIconActive:(BOOL)active purple:(BOOL)purple {
    NSSize sz = NSMakeSize(18, 18);
    NSImage *img = [[NSImage alloc] initWithSize:sz];
    [img lockFocus];
    NSColor *accent = purple
        ? [NSColor colorWithCalibratedRed:0.92 green:0.22 blue:0.90 alpha:1.0]
        : [NSColor colorWithCalibratedRed:0.18 green:0.96 blue:0.29 alpha:1.0];

    [[NSColor colorWithCalibratedRed:0.11 green:0.13 blue:0.14 alpha:0.94] setFill];
    NSRectFill(NSMakeRect(1, 3, 16, 12));

    [(active ? accent : [NSColor colorWithCalibratedWhite:0.55 alpha:0.85]) setStroke];
    NSFrameRectWithWidth(NSMakeRect(1, 3, 16, 12), 1.0);

    if (active) {
        [[NSColor colorWithCalibratedRed:0.04 green:0.05 blue:0.05 alpha:0.92] setFill];
        NSRectFill(NSMakeRect(10, 4, 6, 10));
        [accent setFill];
        NSRectFill(NSMakeRect(10, 4, 1, 10));
    } else {
        [[NSColor colorWithCalibratedWhite:0.45 alpha:0.75] setFill];
        NSRectFill(NSMakeRect(3, 5, 12, 8));
    }
    [img unlockFocus];
    [img setTemplate:NO];
    return img;
}

- (void)setupStatusItem {
    statusItem = [[NSStatusBar systemStatusBar] statusItemWithLength:NSSquareStatusItemLength];
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"ScreenCrag"];

    miToggle = [[NSMenuItem alloc] initWithTitle:@"Busted Screen Active (Ctrl+Opt+Shift+B)"
                                          action:@selector(actionToggle:)
                                   keyEquivalent:@""];
    miToggle.target = self;
    [menu addItem:miToggle];
    [menu addItem:[NSMenuItem separatorItem]];

    for (int i = 0; i < SC_MODE_COUNT; i++) {
        NSString *title = [NSString stringWithUTF8String:sc_mode_display_name((sc_damage_mode_t)i)];
        NSMenuItem *mi = [[NSMenuItem alloc] initWithTitle:title action:@selector(actionSelectMode:) keyEquivalent:@""];
        mi.target = self;
        mi.tag = i;
        miModes[i] = mi;
        [menu addItem:mi];
    }

    [menu addItem:[NSMenuItem separatorItem]];

    miFlicker = [[NSMenuItem alloc] initWithTitle:@"Subtle Hardware Flicker"
                                           action:@selector(actionToggleFlicker:)
                                    keyEquivalent:@""];
    miFlicker.target = self;
    [menu addItem:miFlicker];

    miStartup = [[NSMenuItem alloc] initWithTitle:@"Run at Login (LaunchAgent)"
                                           action:@selector(actionToggleStartup:)
                                    keyEquivalent:@""];
    miStartup.target = self;
    [menu addItem:miStartup];

    NSMenuItem *miRefresh = [[NSMenuItem alloc] initWithTitle:@"Re-detect Laptop Screen"
                                                       action:@selector(actionRedetect:)
                                                keyEquivalent:@""];
    miRefresh.target = self;
    [menu addItem:miRefresh];

    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *miQuit = [[NSMenuItem alloc] initWithTitle:@"Exit (Ctrl+Opt+Shift+Q)"
                                                    action:@selector(actionQuit:)
                                             keyEquivalent:@""];
    miQuit.target = self;
    [menu addItem:miQuit];

    statusItem.menu = menu;
    [self updateTrayUI];
}

- (void)updateTrayUI {
    if (!statusItem) return;
    miToggle.state = effectEnabled ? NSControlStateValueOn : NSControlStateValueOff;
    for (int i = 0; i < SC_MODE_COUNT; i++) {
        miModes[i].state = ((int)settings.mode == i) ? NSControlStateValueOn : NSControlStateValueOff;
    }
    miFlicker.state = settings.flicker_enabled ? NSControlStateValueOn : NSControlStateValueOff;
    miStartup.state = launch_agent_is_enabled() ? NSControlStateValueOn : NSControlStateValueOff;

    statusItem.button.image = [self makeStatusIconActive:effectEnabled purple:(settings.mode == SC_MODE_PURPLE)];
    statusItem.button.toolTip = [NSString stringWithFormat:@"ScreenCrag [%s | %s] %@",
        effectEnabled ? "ON" : "OFF",
        sc_mode_key_name(settings.mode),
        targetName ?: @"No internal panel"];
}

- (void)actionToggle:(id)sender { (void)sender; [self toggleEffect]; }
- (void)actionSelectMode:(NSMenuItem *)sender { [self setMode:(sc_damage_mode_t)sender.tag]; }
- (void)actionToggleFlicker:(id)sender { (void)sender; [self setFlicker:!settings.flicker_enabled]; }
- (void)actionToggleStartup:(id)sender { (void)sender; launch_agent_set_enabled(!launch_agent_is_enabled()); [self updateTrayUI]; }
- (void)actionRedetect:(id)sender { (void)sender; [self refreshDisplayAndRender:YES]; }
- (void)actionQuit:(id)sender { (void)sender; [self quitApp]; }

/* ============================================================================
 * Carbon Global Hotkeys + Unix Socket IPC
 * ============================================================================ */

- (void)setupHotkeys {
    EventTypeSpec et = { kEventClassKeyboard, kEventHotKeyPressed };
    InstallApplicationEventHandler(&hotkey_handler, 1, &et, NULL, NULL);

    UInt32 mods = controlKey | optionKey | shiftKey;
    EventHotKeyID idB = { HOTKEY_SIG, HOTKEY_ID_TOGGLE };
    EventHotKeyID idM = { HOTKEY_SIG, HOTKEY_ID_MODE };
    EventHotKeyID idQ = { HOTKEY_SIG, HOTKEY_ID_QUIT };

    RegisterEventHotKey(kVK_ANSI_B, mods, idB, GetApplicationEventTarget(), 0, &hkToggle);
    RegisterEventHotKey(kVK_ANSI_M, mods, idM, GetApplicationEventTarget(), 0, &hkMode);
    RegisterEventHotKey(kVK_ANSI_Q, mods, idQ, GetApplicationEventTarget(), 0, &hkQuit);
}

- (void)teardownHotkeys {
    if (hkToggle) { UnregisterEventHotKey(hkToggle); hkToggle = NULL; }
    if (hkMode)   { UnregisterEventHotKey(hkMode);   hkMode = NULL; }
    if (hkQuit)   { UnregisterEventHotKey(hkQuit);   hkQuit = NULL; }
}

- (void)startIPCServer {
    get_socket_path(sockPath, sizeof(sockPath));
    unlink(sockPath);

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return;
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sockPath);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(fd, 8) < 0) {
        close(fd);
        return;
    }

    ipcFd = fd;
    ipcSource = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)fd, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(ipcSource, ^{
        int cfd = accept(self->ipcFd, NULL, NULL);
        if (cfd < 0) return;
        char buf[256];
        ssize_t n = read(cfd, buf, sizeof(buf) - 1);
        if (n > 0) {
            buf[n] = '\0';
            while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = '\0';
            char reply[256] = {0};

            if (strcmp(buf, "toggle") == 0) {
                [self toggleEffect];
                snprintf(reply, sizeof(reply), "OK %s\n", self->effectEnabled ? "ON" : "OFF");
            } else if (strcmp(buf, "on") == 0) {
                [self setEffect:YES];
                snprintf(reply, sizeof(reply), "OK ON\n");
            } else if (strcmp(buf, "off") == 0) {
                [self setEffect:NO];
                snprintf(reply, sizeof(reply), "OK OFF\n");
            } else if (strcmp(buf, "next-mode") == 0) {
                [self cycleMode];
                snprintf(reply, sizeof(reply), "OK %s\n", sc_mode_key_name(self->settings.mode));
            } else if (strncmp(buf, "mode ", 5) == 0) {
                sc_damage_mode_t m;
                if (sc_mode_parse(buf + 5, &m)) {
                    [self setMode:m];
                    snprintf(reply, sizeof(reply), "OK %s\n", sc_mode_key_name(m));
                } else {
                    snprintf(reply, sizeof(reply), "ERR unknown mode\n");
                }
            } else if (strncmp(buf, "flicker ", 8) == 0) {
                const char *arg = buf + 8;
                if (strcasecmp(arg, "on") == 0) [self setFlicker:YES];
                else if (strcasecmp(arg, "off") == 0) [self setFlicker:NO];
                else [self setFlicker:!self->settings.flicker_enabled];
                snprintf(reply, sizeof(reply), "OK Flicker=%s\n", self->settings.flicker_enabled ? "True" : "False");
            } else if (strcmp(buf, "status") == 0) {
                snprintf(reply, sizeof(reply), "State=%s Mode=%s Flicker=%s Display=%s (%dx%d@%.0fx) Backend=macos-cocoa\n",
                    self->effectEnabled ? "ON" : "OFF",
                    sc_mode_key_name(self->settings.mode),
                    self->settings.flicker_enabled ? "True" : "False",
                    self->targetName ? [self->targetName UTF8String] : "none",
                    self->bufW, self->bufH, self->backingScale);
            } else if (strcmp(buf, "stop") == 0) {
                snprintf(reply, sizeof(reply), "OK stopping\n");
                (void)write(cfd, reply, strlen(reply));
                close(cfd);
                [self quitApp];
                return;
            } else {
                snprintf(reply, sizeof(reply), "ERR unknown command\n");
            }
            if (reply[0]) (void)write(cfd, reply, strlen(reply));
        }
        close(cfd);
    });
    dispatch_resume(ipcSource);
}

- (void)stopIPCServer {
    if (ipcSource) {
        dispatch_source_cancel(ipcSource);
        ipcSource = nil;
    }
    if (ipcFd >= 0) {
        close(ipcFd);
        ipcFd = -1;
    }
    if (sockPath[0]) unlink(sockPath);
}

- (void)applicationDidFinishLaunching:(NSNotification *)note {
    (void)note;
    [self setupStatusItem];
    [self setupHotkeys];
    [self startIPCServer];

    [[NSNotificationCenter defaultCenter]
        addObserver:self
           selector:@selector(onScreenParamsChanged:)
               name:NSApplicationDidChangeScreenParametersNotification
             object:nil];

    [self refreshDisplayAndRender:YES];
    if (effectEnabled) [self scheduleNextFlicker];
}

- (void)onScreenParamsChanged:(NSNotification *)note {
    (void)note;
    [self refreshDisplayAndRender:NO];
}

- (void)quitApp {
    [self stopFlickerTimer];
    [self teardownHotkeys];
    [self stopIPCServer];
    [overlayWindow orderOut:nil];
    overlayWindow = nil;
    [self freeImages];
    [NSApp terminate:nil];
}

- (void)applicationWillTerminate:(NSNotification *)note {
    (void)note;
    [self stopFlickerTimer];
    [self teardownHotkeys];
    [self stopIPCServer];
    [self freeImages];
}

@end

static void on_posix_signal(int sig) {
    (void)sig;
    dispatch_async(dispatch_get_main_queue(), ^{
        [g_delegate quitApp];
    });
}

static void print_usage(void) {
    printf(
        "ScreenCrag — Realistic broken laptop LCD overlay simulator (macOS)\n\n"
        "Usage:\n"
        "  screencrag                        Start overlay (or toggle ON/OFF if running)\n"
        "  screencrag --toggle               Toggle overlay ON/OFF (starts if not running)\n"
        "  screencrag --on | --off           Explicitly turn overlay ON or OFF\n"
        "  screencrag --mode <preset>        Set preset (Subtle, Natural, Purple, Severe, CrushedCorner, Wrecked, 0-5)\n"
        "  screencrag --next-mode            Cycle to the next severity preset\n"
        "  screencrag --flicker <on|off|toggle>  Control subtle hardware flicker\n"
        "  screencrag --monitor <name|index|primary|auto>  Target specific display (default: auto built-in display)\n"
        "  screencrag --status               Query running daemon status\n"
        "  screencrag --stop                 Stop background ScreenCrag process\n"
        "  screencrag --preview <out.png> [mode]  Render 1920x1080 preview PNG and exit\n"
        "  screencrag --help                 Show this help\n"
    );
}

int main(int argc, const char **argv) {
    @autoreleasepool {
        srand((unsigned)time(NULL) ^ (unsigned)getpid());

        bool arg_toggle = false, arg_stop = false, arg_on = false, arg_off = false;
        bool arg_next_mode = false, arg_status = false;
        const char *arg_mode = NULL, *arg_flicker = NULL, *arg_monitor = NULL;

        for (int i = 1; i < argc; i++) {
            if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
                print_usage();
                return 0;
            } else if (strcmp(argv[i], "--preview") == 0) {
                if (i + 1 >= argc) {
                    fprintf(stderr, "Usage: screencrag --preview <out.png> [mode]\n");
                    return 1;
                }
                const char *out_path = argv[++i];
                sc_damage_mode_t mode = SC_MODE_NATURAL;
                if (i + 1 < argc && argv[i + 1][0] != '-') {
                    sc_mode_parse(argv[++i], &mode);
                }
                const int w = 1920, h = 1080;
                uint8_t *img = (uint8_t *)malloc((size_t)w * (size_t)h * 4);
                if (!img) return 1;
                sc_render_preview_composite(img, w, h, mode);
                int rc = sc_write_bgra_png(out_path, img, w, h);
                free(img);
                if (rc != 0) {
                    fprintf(stderr, "Failed to write preview PNG: %s\n", out_path);
                    return 1;
                }
                printf("Wrote %s (%s)\n", out_path, sc_mode_display_name(mode));
                return 0;
            } else if (strcmp(argv[i], "--toggle") == 0) arg_toggle = true;
            else if (strcmp(argv[i], "--stop") == 0) arg_stop = true;
            else if (strcmp(argv[i], "--on") == 0) arg_on = true;
            else if (strcmp(argv[i], "--off") == 0) arg_off = true;
            else if (strcmp(argv[i], "--next-mode") == 0) arg_next_mode = true;
            else if (strcmp(argv[i], "--status") == 0) arg_status = true;
            else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) arg_mode = argv[++i];
            else if (strcmp(argv[i], "--flicker") == 0 && i + 1 < argc) arg_flicker = argv[++i];
            else if (strcmp(argv[i], "--monitor") == 0 && i + 1 < argc) arg_monitor = argv[++i];
        }

        char resp[256] = {0};
        if (arg_stop) {
            if (send_ipc_command("stop", resp, sizeof(resp)) == 0) fputs(resp, stdout);
            return 0;
        }
        if (arg_status) {
            if (send_ipc_command("status", resp, sizeof(resp)) == 0) { fputs(resp, stdout); return 0; }
            printf("State=STOPPED\n");
            return 1;
        }
        if (arg_next_mode && send_ipc_command("next-mode", resp, sizeof(resp)) == 0) { fputs(resp, stdout); return 0; }
        if (arg_mode) {
            char cmd[128]; snprintf(cmd, sizeof(cmd), "mode %s", arg_mode);
            if (send_ipc_command(cmd, resp, sizeof(resp)) == 0) { fputs(resp, stdout); return 0; }
        }
        if (arg_flicker) {
            char cmd[128]; snprintf(cmd, sizeof(cmd), "flicker %s", arg_flicker);
            if (send_ipc_command(cmd, resp, sizeof(resp)) == 0) { fputs(resp, stdout); return 0; }
        }
        if (arg_on && send_ipc_command("on", resp, sizeof(resp)) == 0) { fputs(resp, stdout); return 0; }
        if (arg_off && send_ipc_command("off", resp, sizeof(resp)) == 0) { fputs(resp, stdout); return 0; }
        if ((arg_toggle || argc == 1) && send_ipc_command("toggle", resp, sizeof(resp)) == 0) { fputs(resp, stdout); return 0; }

        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];

        g_delegate = [[ScreenCragDelegate alloc] init];
        sc_settings_load(&g_delegate->settings);
        if (arg_mode) {
            sc_damage_mode_t m;
            if (sc_mode_parse(arg_mode, &m)) {
                g_delegate->settings.mode = m;
                sc_settings_save(&g_delegate->settings);
            }
        }
        if (arg_flicker) {
            if (strcasecmp(arg_flicker, "on") == 0) g_delegate->settings.flicker_enabled = true;
            else if (strcasecmp(arg_flicker, "off") == 0) g_delegate->settings.flicker_enabled = false;
            sc_settings_save(&g_delegate->settings);
        }
        if (arg_monitor) {
            if (strcasecmp(arg_monitor, "auto") == 0) g_delegate->settings.monitor_override[0] = '\0';
            else snprintf(g_delegate->settings.monitor_override, sizeof(g_delegate->settings.monitor_override), "%s", arg_monitor);
        }
        g_delegate->effectEnabled = !arg_off;

        signal(SIGINT, on_posix_signal);
        signal(SIGTERM, on_posix_signal);

        NSApp.delegate = g_delegate;
        [NSApp run];
    }
    return 0;
}
