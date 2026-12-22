// Bubbles: an ordinary AppKit program. Runs on a real Mac as well.
#import <Cocoa/Cocoa.h>
@interface Bubble : NSObject
@property double x, y, vx, vy, r;
@property(strong) NSColor *color;
@end
@implementation Bubble
@end
@interface Pond : NSView
@property(strong) NSMutableArray<Bubble *> *bubbles;
@property double speed;
@property BOOL paused;
@property(copy) void (^changed)(NSUInteger count);
@end
@implementation Pond
- (instancetype)initWithFrame:(NSRect)f {
    if ((self = [super initWithFrame:f])) {
        _bubbles = [NSMutableArray array];
        _speed = 1;
        for (int i = 0; i < 8; i++) [self addAt:NSMakePoint(60 + i * 55, 60 + (i * 83) % 200)];
    }
    return self;
}
- (void)addAt:(NSPoint)p {
    static int n;
    Bubble *b = [Bubble new];
    b.x = p.x; b.y = p.y; b.r = 14 + (n * 7) % 24;
    b.vx = ((n * 37) % 50 - 25) / 10.0; b.vy = ((n * 53) % 50 - 25) / 10.0;
    b.color = [NSColor colorWithHue:(n % 12) / 12.0 saturation:0.65 brightness:0.95 alpha:0.85];
    n++;
    [self.bubbles addObject:b];
    if (self.changed) self.changed(self.bubbles.count);
    self.needsDisplay = YES;
}
- (void)step {
    if (self.paused) return;
    NSSize s = self.bounds.size;
    for (Bubble *b in self.bubbles) {
        b.x += b.vx * self.speed; b.y += b.vy * self.speed;
        if (b.x < b.r || b.x > s.width - b.r) { b.vx = -b.vx; b.x = MIN(MAX(b.x, b.r), s.width - b.r); }
        if (b.y < b.r || b.y > s.height - b.r) { b.vy = -b.vy; b.y = MIN(MAX(b.y, b.r), s.height - b.r); }
    }
    self.needsDisplay = YES;
}
- (BOOL)acceptsFirstResponder { return YES; }
- (void)mouseDown:(NSEvent *)e { [self addAt:[self convertPoint:e.locationInWindow fromView:nil]]; }
- (void)keyDown:(NSEvent *)e { if ([e.characters isEqualToString:@" "]) self.paused = !self.paused; }
- (void)drawRect:(NSRect)dirty {
    NSGradient *g = [[NSGradient alloc] initWithStartingColor:[NSColor colorWithRed:0.10 green:0.16 blue:0.34 alpha:1] endingColor:[NSColor colorWithRed:0.32 green:0.55 blue:0.78 alpha:1]];
    [g drawInRect:self.bounds angle:90];
    for (Bubble *b in self.bubbles) {
        NSBezierPath *p = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(b.x - b.r, b.y - b.r, b.r * 2, b.r * 2)];
        [b.color setFill]; [p fill];
        [[NSColor colorWithWhite:1 alpha:0.7] setStroke]; p.lineWidth = 1.5; [p stroke];
        [[NSColor colorWithWhite:1 alpha:0.6] setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(b.x - b.r * 0.5, b.y + b.r * 0.2, b.r * 0.4, b.r * 0.4)] fill];
    }
    NSString *s = [NSString stringWithFormat:@"%lu bubbles%@", (unsigned long)self.bubbles.count, self.paused ? @" (paused)" : @""];
    [s drawAtPoint:NSMakePoint(12, 10) withAttributes:@{NSFontAttributeName : [NSFont boldSystemFontOfSize:13], NSForegroundColorAttributeName : NSColor.whiteColor}];
}
@end
@interface Delegate : NSObject <NSApplicationDelegate, NSTextFieldDelegate>
@property(strong) NSWindow *window;
@property(strong) Pond *pond;
@property(strong) NSTextField *label, *name;
@end
@implementation Delegate
- (void)applicationDidFinishLaunching:(NSNotification *)n {
    self.window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 540, 380) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    self.window.title = @"Bubbles";
    NSView *v = self.window.contentView;
    self.pond = [[Pond alloc] initWithFrame:NSMakeRect(0, 50, 540, 330)];
    self.pond.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [v addSubview:self.pond];
    NSButton *pop = [NSButton buttonWithTitle:@"Pop all" target:self action:@selector(pop:)];
    pop.frame = NSMakeRect(10, 10, 90, 30);
    [v addSubview:pop];
    NSSlider *sl = [NSSlider sliderWithValue:1 minValue:0 maxValue:4 target:self action:@selector(speed:)];
    sl.frame = NSMakeRect(110, 12, 140, 26);
    [v addSubview:sl];
    self.name = [NSTextField textFieldWithString:@"Clawd"];
    self.name.frame = NSMakeRect(262, 13, 110, 24);
    self.name.delegate = self;
    [v addSubview:self.name];
    self.label = [NSTextField labelWithString:@"Hello, Clawd"];
    self.label.frame = NSMakeRect(384, 14, 150, 20);
    [v addSubview:self.label];
    __weak Delegate *me = self;
    self.pond.changed = ^(NSUInteger c) { me.window.title = [NSString stringWithFormat:@"Bubbles - %lu", (unsigned long)c]; };
    [NSTimer scheduledTimerWithTimeInterval:1 / 30.0 target:self.pond selector:@selector(step) userInfo:nil repeats:YES];
    [self.window center];
    [self.window makeKeyAndOrderFront:nil];
    [self.window makeFirstResponder:self.pond];
    [NSApp activateIgnoringOtherApps:YES];
}
- (void)controlTextDidChange:(NSNotification *)n { self.label.stringValue = [@"Hello, " stringByAppendingString:self.name.stringValue]; }
- (void)speed:(NSSlider *)s { self.pond.speed = s.doubleValue; }
- (void)pop:(id)sender {
    NSAlert *a = [NSAlert new];
    a.messageText = @"Pop every bubble?";
    a.informativeText = @"This is a Mac program (AppKit) running on Tandem OS.";
    [a addButtonWithTitle:@"Pop"]; [a addButtonWithTitle:@"Cancel"];
    if ([a runModal] == NSAlertFirstButtonReturn) { [self.pond.bubbles removeAllObjects]; self.pond.changed(0); self.pond.needsDisplay = YES; }
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a { return YES; }
@end
int main(void) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        Delegate *d = [Delegate new];
        app.delegate = d;
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        [app run];
    }
    return 0;
}
